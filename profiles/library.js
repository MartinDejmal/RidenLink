"use strict";

// Standalone format-1 validator shared by the browser and Electron.
(function (root) {
  const MAX_UINT32 = 0xffffffff;
  const MAX_INPUT_BYTES = 1024 * 1024;
  const MAX_ITEMS = 1000;
  const LIMIT_FIELDS = ["max_voltage_mv", "max_current_ma", "max_power_mw"];

  function fail(message) { throw new Error(message); }

  function fields(obj, expected, location) {
    if (!obj || typeof obj !== "object" || Array.isArray(obj)) {
      fail(`${location} musí být objekt JSON.`);
    }
    const keys = Object.keys(obj);
    if (keys.length !== expected.length || expected.some(key => !Object.hasOwn(obj, key))) {
      fail(`${location} musí obsahovat přesně pole ${expected.join(", ")}.`);
    }
  }

  function integer(value, location, min = 0, max = MAX_UINT32) {
    if (!Number.isInteger(value) || value < min || value > max) {
      fail(`${location} musí být celé číslo v rozsahu ${min} až ${max}.`);
    }
    return value === 0 ? 0 : value;
  }

  function name(value, location) {
    if (typeof value !== "string" || /\p{C}|[^\S ]/u.test(value)) {
      fail(`${location} musí být čitelný text bez řídicích znaků.`);
    }
    const normalized = value.normalize("NFC").replace(/^ +| +$/g, "");
    const length = Array.from(normalized).length;
    if (length < 1 || length > 80) fail(`${location} musí mít délku 1 až 80 znaků.`);
    return normalized;
  }

  // Unicode full case-fold differs from per-code-point lowercase for these characters.
  // Table generated from Python's Unicode 17.0 casefold mappings.
  const CASE_FOLD = {
    "µ": "μ", "ß": "ss", "ŉ": "ʼn", "ſ": "s", "ǰ": "ǰ",
    "ͅ": "ι", "ΐ": "ΐ", "ΰ": "ΰ", "ς": "σ", "ϐ": "β",
    "ϑ": "θ", "ϕ": "φ", "ϖ": "π", "ϰ": "κ", "ϱ": "ρ",
    "ϵ": "ε", "և": "եւ", "Ꭰ": "Ꭰ", "Ꭱ": "Ꭱ", "Ꭲ": "Ꭲ",
    "Ꭳ": "Ꭳ", "Ꭴ": "Ꭴ", "Ꭵ": "Ꭵ", "Ꭶ": "Ꭶ", "Ꭷ": "Ꭷ",
    "Ꭸ": "Ꭸ", "Ꭹ": "Ꭹ", "Ꭺ": "Ꭺ", "Ꭻ": "Ꭻ", "Ꭼ": "Ꭼ",
    "Ꭽ": "Ꭽ", "Ꭾ": "Ꭾ", "Ꭿ": "Ꭿ", "Ꮀ": "Ꮀ", "Ꮁ": "Ꮁ",
    "Ꮂ": "Ꮂ", "Ꮃ": "Ꮃ", "Ꮄ": "Ꮄ", "Ꮅ": "Ꮅ", "Ꮆ": "Ꮆ",
    "Ꮇ": "Ꮇ", "Ꮈ": "Ꮈ", "Ꮉ": "Ꮉ", "Ꮊ": "Ꮊ", "Ꮋ": "Ꮋ",
    "Ꮌ": "Ꮌ", "Ꮍ": "Ꮍ", "Ꮎ": "Ꮎ", "Ꮏ": "Ꮏ", "Ꮐ": "Ꮐ",
    "Ꮑ": "Ꮑ", "Ꮒ": "Ꮒ", "Ꮓ": "Ꮓ", "Ꮔ": "Ꮔ", "Ꮕ": "Ꮕ",
    "Ꮖ": "Ꮖ", "Ꮗ": "Ꮗ", "Ꮘ": "Ꮘ", "Ꮙ": "Ꮙ", "Ꮚ": "Ꮚ",
    "Ꮛ": "Ꮛ", "Ꮜ": "Ꮜ", "Ꮝ": "Ꮝ", "Ꮞ": "Ꮞ", "Ꮟ": "Ꮟ",
    "Ꮠ": "Ꮠ", "Ꮡ": "Ꮡ", "Ꮢ": "Ꮢ", "Ꮣ": "Ꮣ", "Ꮤ": "Ꮤ",
    "Ꮥ": "Ꮥ", "Ꮦ": "Ꮦ", "Ꮧ": "Ꮧ", "Ꮨ": "Ꮨ", "Ꮩ": "Ꮩ",
    "Ꮪ": "Ꮪ", "Ꮫ": "Ꮫ", "Ꮬ": "Ꮬ", "Ꮭ": "Ꮭ", "Ꮮ": "Ꮮ",
    "Ꮯ": "Ꮯ", "Ꮰ": "Ꮰ", "Ꮱ": "Ꮱ", "Ꮲ": "Ꮲ", "Ꮳ": "Ꮳ",
    "Ꮴ": "Ꮴ", "Ꮵ": "Ꮵ", "Ꮶ": "Ꮶ", "Ꮷ": "Ꮷ", "Ꮸ": "Ꮸ",
    "Ꮹ": "Ꮹ", "Ꮺ": "Ꮺ", "Ꮻ": "Ꮻ", "Ꮼ": "Ꮼ", "Ꮽ": "Ꮽ",
    "Ꮾ": "Ꮾ", "Ꮿ": "Ꮿ", "Ᏸ": "Ᏸ", "Ᏹ": "Ᏹ", "Ᏺ": "Ᏺ",
    "Ᏻ": "Ᏻ", "Ᏼ": "Ᏼ", "Ᏽ": "Ᏽ", "ᏸ": "Ᏸ", "ᏹ": "Ᏹ",
    "ᏺ": "Ᏺ", "ᏻ": "Ᏻ", "ᏼ": "Ᏼ", "ᏽ": "Ᏽ", "ᲀ": "в",
    "ᲁ": "д", "ᲂ": "о", "ᲃ": "с", "ᲄ": "т", "ᲅ": "т",
    "ᲆ": "ъ", "ᲇ": "ѣ", "ᲈ": "ꙋ", "ẖ": "ẖ", "ẗ": "ẗ",
    "ẘ": "ẘ", "ẙ": "ẙ", "ẚ": "aʾ", "ẛ": "ṡ", "ẞ": "ss",
    "ὐ": "ὐ", "ὒ": "ὒ", "ὔ": "ὔ", "ὖ": "ὖ", "ᾀ": "ἀι",
    "ᾁ": "ἁι", "ᾂ": "ἂι", "ᾃ": "ἃι", "ᾄ": "ἄι", "ᾅ": "ἅι",
    "ᾆ": "ἆι", "ᾇ": "ἇι", "ᾈ": "ἀι", "ᾉ": "ἁι", "ᾊ": "ἂι",
    "ᾋ": "ἃι", "ᾌ": "ἄι", "ᾍ": "ἅι", "ᾎ": "ἆι", "ᾏ": "ἇι",
    "ᾐ": "ἠι", "ᾑ": "ἡι", "ᾒ": "ἢι", "ᾓ": "ἣι", "ᾔ": "ἤι",
    "ᾕ": "ἥι", "ᾖ": "ἦι", "ᾗ": "ἧι", "ᾘ": "ἠι", "ᾙ": "ἡι",
    "ᾚ": "ἢι", "ᾛ": "ἣι", "ᾜ": "ἤι", "ᾝ": "ἥι", "ᾞ": "ἦι",
    "ᾟ": "ἧι", "ᾠ": "ὠι", "ᾡ": "ὡι", "ᾢ": "ὢι", "ᾣ": "ὣι",
    "ᾤ": "ὤι", "ᾥ": "ὥι", "ᾦ": "ὦι", "ᾧ": "ὧι", "ᾨ": "ὠι",
    "ᾩ": "ὡι", "ᾪ": "ὢι", "ᾫ": "ὣι", "ᾬ": "ὤι", "ᾭ": "ὥι",
    "ᾮ": "ὦι", "ᾯ": "ὧι", "ᾲ": "ὰι", "ᾳ": "αι", "ᾴ": "άι",
    "ᾶ": "ᾶ", "ᾷ": "ᾶι", "ᾼ": "αι", "ι": "ι", "ῂ": "ὴι",
    "ῃ": "ηι", "ῄ": "ήι", "ῆ": "ῆ", "ῇ": "ῆι", "ῌ": "ηι",
    "ῒ": "ῒ", "ΐ": "ΐ", "ῖ": "ῖ", "ῗ": "ῗ", "ῢ": "ῢ",
    "ΰ": "ΰ", "ῤ": "ῤ", "ῦ": "ῦ", "ῧ": "ῧ", "ῲ": "ὼι",
    "ῳ": "ωι", "ῴ": "ώι", "ῶ": "ῶ", "ῷ": "ῶι", "ῼ": "ωι",
    "ꭰ": "Ꭰ", "ꭱ": "Ꭱ", "ꭲ": "Ꭲ", "ꭳ": "Ꭳ", "ꭴ": "Ꭴ",
    "ꭵ": "Ꭵ", "ꭶ": "Ꭶ", "ꭷ": "Ꭷ", "ꭸ": "Ꭸ", "ꭹ": "Ꭹ",
    "ꭺ": "Ꭺ", "ꭻ": "Ꭻ", "ꭼ": "Ꭼ", "ꭽ": "Ꭽ", "ꭾ": "Ꭾ",
    "ꭿ": "Ꭿ", "ꮀ": "Ꮀ", "ꮁ": "Ꮁ", "ꮂ": "Ꮂ", "ꮃ": "Ꮃ",
    "ꮄ": "Ꮄ", "ꮅ": "Ꮅ", "ꮆ": "Ꮆ", "ꮇ": "Ꮇ", "ꮈ": "Ꮈ",
    "ꮉ": "Ꮉ", "ꮊ": "Ꮊ", "ꮋ": "Ꮋ", "ꮌ": "Ꮌ", "ꮍ": "Ꮍ",
    "ꮎ": "Ꮎ", "ꮏ": "Ꮏ", "ꮐ": "Ꮐ", "ꮑ": "Ꮑ", "ꮒ": "Ꮒ",
    "ꮓ": "Ꮓ", "ꮔ": "Ꮔ", "ꮕ": "Ꮕ", "ꮖ": "Ꮖ", "ꮗ": "Ꮗ",
    "ꮘ": "Ꮘ", "ꮙ": "Ꮙ", "ꮚ": "Ꮚ", "ꮛ": "Ꮛ", "ꮜ": "Ꮜ",
    "ꮝ": "Ꮝ", "ꮞ": "Ꮞ", "ꮟ": "Ꮟ", "ꮠ": "Ꮠ", "ꮡ": "Ꮡ",
    "ꮢ": "Ꮢ", "ꮣ": "Ꮣ", "ꮤ": "Ꮤ", "ꮥ": "Ꮥ", "ꮦ": "Ꮦ",
    "ꮧ": "Ꮧ", "ꮨ": "Ꮨ", "ꮩ": "Ꮩ", "ꮪ": "Ꮪ", "ꮫ": "Ꮫ",
    "ꮬ": "Ꮬ", "ꮭ": "Ꮭ", "ꮮ": "Ꮮ", "ꮯ": "Ꮯ", "ꮰ": "Ꮰ",
    "ꮱ": "Ꮱ", "ꮲ": "Ꮲ", "ꮳ": "Ꮳ", "ꮴ": "Ꮴ", "ꮵ": "Ꮵ",
    "ꮶ": "Ꮶ", "ꮷ": "Ꮷ", "ꮸ": "Ꮸ", "ꮹ": "Ꮹ", "ꮺ": "Ꮺ",
    "ꮻ": "Ꮻ", "ꮼ": "Ꮼ", "ꮽ": "Ꮽ", "ꮾ": "Ꮾ", "ꮿ": "Ꮿ",
    "ﬀ": "ff", "ﬁ": "fi", "ﬂ": "fl", "ﬃ": "ffi", "ﬄ": "ffl",
    "ﬅ": "st", "ﬆ": "st", "ﬓ": "մն", "ﬔ": "մե", "ﬕ": "մի",
    "ﬖ": "վն", "ﬗ": "մխ",
  };

  function nameKey(value) {
    return Array.from(value, char => CASE_FOLD[char] ?? char.toLowerCase()).join("").normalize("NFC");
  }

  function uniqueName(value, seen, location) {
    const key = nameKey(value);
    if (seen.has(key)) fail(`${location} má duplicitní název.`);
    seen.add(key);
  }

  function compareNames(a, b) {
    const left = Array.from(nameKey(a.name), char => char.codePointAt(0));
    const right = Array.from(nameKey(b.name), char => char.codePointAt(0));
    for (let i = 0; i < Math.min(left.length, right.length); i++) {
      if (left[i] !== right[i]) return left[i] - right[i];
    }
    return left.length - right.length;
  }

  function assemblyLimits(limits) {
    if (limits == null) return {};
    if (typeof limits !== "object" || Array.isArray(limits) || Object.keys(limits).some(key => !LIMIT_FIELDS.includes(key))) {
      fail("Neplatné meze sestavy.");
    }
    return Object.fromEntries(Object.entries(limits).map(([field, value]) => [field, integer(value, `Meze sestavy.${field}`, 1)]));
  }

  function validate(document, limits) {
    limits = assemblyLimits(limits);
    fields(document, ["schema_version", "loads", "profiles"], "Knihovna");
    integer(document.schema_version, "schema_version", 1, 1);
    if (!Array.isArray(document.loads) || !Array.isArray(document.profiles)) {
      fail("loads a profiles musí být pole JSON.");
    }
    if (document.loads.length > MAX_ITEMS || document.profiles.length > MAX_ITEMS) {
      fail(`Knihovna smí obsahovat nejvýše ${MAX_ITEMS} zátěží a ${MAX_ITEMS} profilů.`);
    }
    const loads = new Map();
    const loadNames = new Set();
    for (const [index, obj] of document.loads.entries()) {
      const at = `loads[${index}]`;
      fields(obj, ["load_id", "name", ...LIMIT_FIELDS], at);
      const item = {
        load_id: integer(obj.load_id, `${at}.load_id`, 1),
        name: name(obj.name, `${at}.name`),
        max_voltage_mv: integer(obj.max_voltage_mv, `${at}.max_voltage_mv`, 1),
        max_current_ma: integer(obj.max_current_ma, `${at}.max_current_ma`, 1),
        max_power_mw: integer(obj.max_power_mw, `${at}.max_power_mw`, 1),
      };
      if (loads.has(item.load_id)) fail(`${at} má duplicitní load_id.`);
      uniqueName(item.name, loadNames, at);
      loads.set(item.load_id, item);
    }
    const profiles = [];
    const profileNames = new Set();
    for (const [index, obj] of document.profiles.entries()) {
      const at = `profiles[${index}]`;
      fields(obj, ["name", "load_id", "voltage_mv", "current_ma"], at);
      const loadId = integer(obj.load_id, `${at}.load_id`, 1);
      const load = loads.get(loadId);
      if (!load) fail(`${at}.load_id odkazuje na neznámou zátěž.`);
      const voltage = integer(obj.voltage_mv, `${at}.voltage_mv`);
      const current = integer(obj.current_ma, `${at}.current_ma`);
      if (voltage % 10) fail(`${at}.voltage_mv musí být násobkem 10 mV.`);
      if (voltage > Math.min(load.max_voltage_mv, limits.max_voltage_mv ?? MAX_UINT32)) fail(`${at} překračuje mez napětí.`);
      if (current > Math.min(load.max_current_ma, limits.max_current_ma ?? MAX_UINT32)) fail(`${at} překračuje mez proudu.`);
      const power = BigInt(Math.min(load.max_power_mw, limits.max_power_mw ?? MAX_UINT32)) * 1000n;
      if (BigInt(voltage) * BigInt(current) > power) fail(`${at} překračuje mez výkonu U×I.`);
      const item = {name: name(obj.name, `${at}.name`), load_id: loadId, voltage_mv: voltage, current_ma: current};
      uniqueName(item.name, profileNames, at);
      profiles.push(item);
    }
    return {schema_version: 1, loads: [...loads.values()].sort((a, b) => a.load_id - b.load_id), profiles: profiles.sort(compareNames)};
  }

  // JSON.parse alone loses duplicate keys and the original numeric spelling.
  function parse(text, limits) {
    if (typeof text !== "string") fail("Soubor neobsahuje platný UTF-8 JSON.");
    if (new TextEncoder().encode(text).length > MAX_INPUT_BYTES) fail("Soubor knihovny přesahuje 1 MiB.");
    if (text.startsWith("\ufeff")) text = text.slice(1);
    let position = 0;
    const token = /[ \r\n\t]*("(?:[^"\\\u0000-\u001f]|\\(?:["\\/bfnrt]|u[0-9a-fA-F]{4}))*"|-?(?:0|[1-9]\d*)(?:\.\d+)?(?:[eE][+-]?\d+)?|true|false|null|[{}\[\]:,])/y;

    function invalid() { fail("Soubor neobsahuje platný UTF-8 JSON."); }
    function next() {
      token.lastIndex = position;
      const match = token.exec(text);
      if (!match) invalid();
      position = token.lastIndex;
      return match[1];
    }

    function value(start, depth) {
      if (depth > 32) invalid();
      if (start === "{") {
        const result = Object.create(null);
        let key = next();
        if (key === "}") return result;
        while (true) {
          if (!key.startsWith('"')) invalid();
          key = JSON.parse(key);
          if (Object.hasOwn(result, key)) fail("Duplicitní klíč JSON.");
          if (next() !== ":") invalid();
          result[key] = value(next(), depth + 1);
          const separator = next();
          if (separator === "}") return result;
          if (separator !== ",") invalid();
          key = next();
        }
      }
      if (start === "[") {
        const result = [];
        let item = next();
        if (item === "]") return result;
        while (true) {
          result.push(value(item, depth + 1));
          const separator = next();
          if (separator === "]") return result;
          if (separator !== ",") invalid();
          item = next();
        }
      }
      if (start.startsWith('"') || start === "true" || start === "false" || start === "null") return JSON.parse(start);
      if (/^-?\d/.test(start)) {
        if (/[.eE]/.test(start)) fail("Číselné položky musí být zapsány jako celá čísla.");
        return Number(start);
      }
      invalid();
    }

    const document = value(next(), 0);
    if (!/^[ \r\n\t]*$/.test(text.slice(position))) invalid();
    return validate(document, limits);
  }

  function stringify(document, limits) {
    return JSON.stringify(validate(document, limits), null, 2) + "\n";
  }

  const api = Object.freeze({parse, validate, stringify});
  root.RidenProfiles = api;
  if (typeof module !== "undefined" && module.exports) module.exports = api;
})(globalThis);
