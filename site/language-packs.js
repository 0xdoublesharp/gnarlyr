(() => {
  "use strict";
  const encoder = new TextEncoder();
  const decoder = new TextDecoder("utf-8", {fatal: true, ignoreBOM: true});
  const headerBytes = 56;
  const needsExtraFont = 1;
  const rtlFlag = 2;
  const knownFlags = needsExtraFont | rtlFlag;
  const rtlCodes = new Set(["ar", "he", "iw", "fa", "ur", "yi"]);

  function hasRtlCodepoints(text) {
    for (const character of text) {
      const point = character.codePointAt(0);
      if ((point >= 0x05D0 && point <= 0x05EA) || (point >= 0x05F0 && point <= 0x05F4) ||
          (point >= 0x0620 && point <= 0x064A) || (point >= 0x066E && point <= 0x06D5) ||
          (point >= 0x06FA && point <= 0x089F) || (point >= 0xFB1D && point <= 0xFDFF) ||
          (point >= 0xFE70 && point <= 0xFEFC)) {
        return true;
      }
    }
    return false;
  }

  function isRtlLanguage(code, name) {
    return rtlCodes.has(code.split("-")[0].toLowerCase()) || hasRtlCodepoints(name);
  }

  function fail(message) {
    throw new Error(message);
  }

  function catalogue(value) {
    const current = value || globalThis.LANGUAGE_CATALOGUE;
    if (!current || !Array.isArray(current.entries) || !Array.isArray(current.glyphs)) {
      fail("The language template could not load. Reload this page and try again.");
    }
    return current;
  }

  function encode(text, label) {
    for (const character of text) {
      const value = character.codePointAt(0);
      if (value >= 0xD800 && value <= 0xDFFF) fail(`${label} contains invalid text.`);
    }
    return encoder.encode(text);
  }

  function decode(bytes, label) {
    try {
      return decoder.decode(bytes);
    } catch {
      return fail(`${label} is not valid UTF-8 text.`);
    }
  }

  function checkCode(code, info) {
    if (!code || /[^A-Za-z0-9-]/.test(code) || code.length > info.code_limit) {
      fail(`Use a language code of 1–${info.code_limit} letters, digits, or hyphens, such as es or pt-BR.`);
    }
  }

  function checkName(name, info) {
    if (!name || [...name].some(character => character !== " " && /[\p{C}\p{Z}]/u.test(character))) {
      fail("Use a nonempty native language name on one printable line.");
    }
    if (encode(name, "Language name").length >= info.name_bytes) {
      fail(`The native language name must fit in ${info.name_bytes - 1} UTF-8 bytes.`);
    }
  }

  function placeholders(text) {
    return [...new Set([...text.matchAll(/\{(\d)\}/g)].map(match => match[1]))].sort().join(",");
  }

  function checkTexts(texts, info) {
    const drawable = new Set(info.glyphs);
    const extra = info.extra_glyph_ranges ?? [];
    let needsExtra = false;
    for (const entry of info.entries) {
      const text = texts[entry.id];
      if (!text) fail(`${entry.id} must not be empty.`);
      if (placeholders(text) !== placeholders(entry.english)) {
        fail(`${entry.id} must keep the placeholders from its English text.`);
      }
      for (const character of text) {
        const point = character.codePointAt(0);
        if (character === "\n" || drawable.has(point)) continue;
        if (!extra.some(([first, last]) => point >= first && point <= last)) {
          fail(`${entry.id} uses a character the player cannot display: U+${point.toString(16).toUpperCase().padStart(4, "0")}.`);
        }
        needsExtra = true;
      }
      encode(text, entry.id);
    }
    return needsExtra;
  }

  function trimText(text) {
    return text.replace(/^[\p{White_Space}\x1c-\x1f]+|[\p{White_Space}\x1c-\x1f]+$/gu, "");
  }

  function parseTranslation(text, value) {
    const info = catalogue(value);
    const known = new Set(info.entries.map(entry => entry.id));
    const result = Object.create(null);
    const lines = text.split(/\r\n|[\n\v\f\r\x1c-\x1e\u0085\u2028\u2029]/);
    lines.forEach((line, index) => {
      if (!trimText(line) || trimText(line).startsWith("#")) return;
      const match = /^(STR_[A-Z0-9_]+)\s*=\s*(.*)$/.exec(line);
      if (!match) fail(`Line ${index + 1}: use STR_NAME = translated text.`);
      const id = match[1];
      if (!known.has(id)) fail(`Line ${index + 1}: ${id} is not in this firmware's template.`);
      if (Object.hasOwn(result, id)) fail(`Line ${index + 1}: ${id} appears twice.`);
      result[id] = trimText(match[2]).replaceAll("\\n", "\n");
    });
    return result;
  }

  function fnv(bytes, start = 2166136261) {
    let result = start;
    for (const byte of bytes) result = Math.imul(result ^ byte, 16777619) >>> 0;
    return result;
  }

  const indexBytes = 4;
  const rowBytes = 16;

  function checksum(bytes, end) {
    return fnv(bytes.subarray(20, end), fnv(bytes.subarray(0, 16)));
  }

  function indexEnd(count) {
    return headerBytes + indexBytes + count * rowBytes;
  }

  function memoryNeed(residentEnd, moduleSizes, info) {
    const resident = Math.ceil(residentEnd / info.memory_align) * info.memory_align;
    return resident + Math.max(0, ...moduleSizes);
  }

  function textBlock(ids, texts) {
    const strings = ids.map(id => encode(texts[id], id));
    const table = ids.length * 2;
    const size = table + strings.reduce((total, item) => total + item.length + 1, 0);
    if (size - table > 0x10000) fail("This pack's text is too long for the player.");
    const block = new Uint8Array(size);
    const view = new DataView(block.buffer);
    let cursor = table;
    strings.forEach((item, index) => {
      view.setUint16(index * 2, cursor - table, true);
      block.set(item, cursor);
      cursor += item.length + 1;
    });
    return block;
  }

  function buildPack(code, name, text, value) {
    const info = catalogue(value);
    checkCode(code, info);
    checkName(name, info);
    const translations = parseTranslation(text, info);
    if (translations[info.name_id] && translations[info.name_id] !== name) {
      fail(`The native name must match ${info.name_id} in your translation.`);
    }
    translations[info.name_id] = name;
    const texts = Object.fromEntries(info.entries.map(entry => [entry.id, translations[entry.id] || entry.english]));
    const needsExtra = checkTexts(texts, info);
    const blocks = info.segments.map(segment => textBlock(segment.ids, texts));
    const start = indexEnd(blocks.length);
    const size = start + blocks.reduce((total, block) => total + block.length, 0);
    const need = memoryNeed(start + blocks[0].length, blocks.slice(1).map(block => block.length), info);
    if (need > info.pack_limit) {
      fail(`This pack needs ${need.toLocaleString()} bytes of player memory. Shorten the text to fit ${info.pack_limit.toLocaleString()} bytes.`);
    }
    if (size > info.file_limit) fail(`This pack is ${size.toLocaleString()} bytes. Shorten the text to fit ${info.file_limit.toLocaleString()} bytes.`);
    const bytes = new Uint8Array(size);
    const view = new DataView(bytes.buffer);
    bytes.set(encode(info.magic, "Pack format"));
    view.setUint16(4, info.version, true);
    view.setUint16(6, info.entries.length, true);
    view.setUint32(8, size, true);
    view.setUint32(12, info.catalogue_hash, true);
    bytes.set(encode(code, "Language code"), 20);
    bytes.set(encode(name, "Language name"), 20 + info.code_bytes);
    const rtl = isRtlLanguage(code, name);
    view.setUint16(headerBytes, blocks.length, true);
    view.setUint16(headerBytes + 2, (needsExtra ? needsExtraFont : 0) | (rtl ? rtlFlag : 0), true);
    let cursor = start;
    blocks.forEach((block, index) => {
      const row = headerBytes + indexBytes + index * rowBytes;
      view.setUint16(row, info.segments[index].module, true);
      view.setUint16(row + 2, info.segments[index].ids.length, true);
      view.setUint32(row + 4, cursor, true);
      view.setUint32(row + 8, block.length, true);
      view.setUint32(row + 12, fnv(block), true);
      bytes.set(block, cursor);
      cursor += block.length;
    });
    view.setUint32(16, checksum(bytes, start), true);
    return bytes;
  }

  function metadata(bytes, label) {
    const end = bytes.indexOf(0);
    if (end <= 0 || bytes.subarray(end + 1).some(byte => byte !== 0)) {
      fail(`${label} must be nonempty and zero-padded.`);
    }
    return decode(bytes.subarray(0, end), label);
  }

  function segmentTexts(bytes, segment, texts) {
    const count = segment.ids.length;
    const body = bytes.subarray(count * 2);
    if (body[body.length - 1] !== 0) fail("This language pack's text is incomplete.");
    decode(body, "Pack text");
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    segment.ids.forEach((id, index) => {
      const offset = view.getUint16(index * 2, true);
      if (offset >= body.length || (offset > 0 && body[offset - 1] !== 0)) fail(`${id} has an invalid text offset.`);
      const end = body.indexOf(0, offset);
      if (end < 0) fail(`${id} is incomplete.`);
      texts[id] = decode(body.subarray(offset, end), id);
    });
  }

  function inspectPack(data, value) {
    const info = catalogue(value);
    const bytes = data instanceof ArrayBuffer ? new Uint8Array(data) : Uint8Array.from(data);
    if (bytes.length < headerBytes + indexBytes) fail("This file is shorter than a language-pack header.");
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    const count = view.getUint16(6, true);
    const size = view.getUint32(8, true);
    if (decode(bytes.subarray(0, 4), "Pack format") !== info.magic || view.getUint16(4, true) !== info.version) {
      fail(`This is not a version ${info.version} language pack. Build it again with the current template.`);
    }
    const segments = view.getUint16(headerBytes, true);
    const flags = view.getUint16(headerBytes + 2, true);
    const start = indexEnd(segments);
    if (size !== bytes.length || size > info.file_limit || bytes.length < start) {
      fail("This language pack has an invalid size or is incomplete.");
    }
    if ((flags & ~knownFlags) !== 0) fail("This language pack has unsupported flags. Build it again with the current template.");
    if (view.getUint32(16, true) !== checksum(bytes, start)) fail("This language pack's checksum does not match. Copy or build it again.");
    if (count !== info.entries.length || view.getUint32(12, true) !== info.catalogue_hash || segments !== info.segments.length) {
      fail("This pack belongs to a different firmware template. Rebuild it with the current template.");
    }
    const code = metadata(bytes.subarray(20, 20 + info.code_bytes), "Language code");
    const name = metadata(bytes.subarray(20 + info.code_bytes, headerBytes), "Language name");
    checkCode(code, info);
    checkName(name, info);
    const texts = Object.create(null);
    const sizes = [];
    const rows = [];
    let cursor = start;
    info.segments.forEach((segment, index) => {
      const row = headerBytes + indexBytes + index * rowBytes;
      const offset = view.getUint32(row + 4, true);
      const length = view.getUint32(row + 8, true);
      if (view.getUint16(row, true) !== segment.module || view.getUint16(row + 2, true) !== segment.ids.length) {
        fail("This pack belongs to a different firmware template. Rebuild it with the current template.");
      }
      if (offset !== cursor || length <= segment.ids.length * 2 || offset + length > bytes.length ||
          fnv(bytes.subarray(offset, offset + length)) !== view.getUint32(row + 12, true)) {
        fail("This language pack's text is damaged or incomplete. Copy or build it again.");
      }
      segmentTexts(bytes.subarray(offset, offset + length), segment, texts);
      rows.push({module: segment.module, count: segment.ids.length, offset, size: length});
      sizes.push(length);
      cursor += length;
    });
    if (cursor !== bytes.length) fail("This language pack has an invalid size or is incomplete.");
    const memory = memoryNeed(start + sizes[0], sizes.slice(1), info);
    if (memory > info.pack_limit) fail(`This pack needs ${memory.toLocaleString()} bytes of player memory; the player has ${info.pack_limit.toLocaleString()}.`);
    if (texts[info.name_id] !== name) fail("The pack's native name does not match its language-name text.");
    const needsExtra = (flags & needsExtraFont) !== 0;
    const rtl = (flags & rtlFlag) !== 0;
    if (checkTexts(texts, info) !== needsExtra) {
      fail("This language pack's extra-font flag does not match its characters.");
    }
    return {code, name, version: info.version, count, size, memory, catalogue_hash: info.catalogue_hash,
      segments: rows, needs_extra_font: needsExtra, rtl, texts};
  }

  function templateText(value) {
    const info = catalogue(value);
    return "# Translate the text after '='. Keep names and {0} placeholders.\n# Missing or empty entries use English. Write \\n for a line break.\n\n" +
      info.entries.map(entry => `${entry.id} = ${entry.english.replaceAll("\n", "\\n")}`).join("\n") + "\n";
  }

  globalThis.LanguagePacks = Object.freeze({parseTranslation, buildPack, inspectPack, templateText});
  if (typeof document === "undefined") return;
  const form = document.getElementById("language-builder");
  if (!form) return;
  const byId = id => document.getElementById(id);
  const codeInput = byId("language-code");
  const firmware = byId("language-firmware");
  const nameInput = byId("language-name");
  const textInput = byId("translation-text");
  const error = byId("language-error");
  const ready = byId("pack-ready");
  const download = byId("download-pack");
  // Official starter pack hashes for Gnarlyr 1.0 and 1.1.
  const officialPacks = new Map([
    ["de", ["6199d713e4320fb64cac6f25c67f1106e27f4a01feceebf4101fce06df89dca8", "8422c458beb64daaeeb9da37f6a0b72c055fe21c82937a868ff729068dde512d", "f9085b64d8df509ad25535fb188398cff92381d40f68f2d31864be9d2d67f779", "1e89a90fe19d967d42cd0b4d8fa72d405c3bfe58ff49cc6e80f69b3e1586c214", "08cba8248742d1f99d86f8483a727b224d2918ab5be079576cc2df567fc09087", "c02a6f356c18d3b5eb8c33db0a3077596640e627a14c7513f09dd0d743d547c1"]],
    ["es", ["ce5a07dddd8b65dec65b7e71b31d61827070ae44b42d23d4944d8e6cd930bd4e", "f81b54b28f6a482134aab2e23db4b3ff7a0fcd0cd6ceb6747f0ee47442ad8ba1", "8a6ef0bd100f548a7a5131a2e0b6d91f95d8be37be077d140c45bbe238da2948", "080ac67487fecc021019f92866061e57030f69ee696a5b9b911514d5d1d3a647", "f638f059668a237006749b0306359c2054008fc922ecf92c3eb01d0ec2cf8c2d", "998d2cadba1a37fa248d43fc402c27442518c04ede931751d367af73350075ee"]],
    ["fr", ["4409aaa758ba7c7a295df39a1c83375a7c6c497cde97cbad73f474ccd63a58b1", "f8dece7ffcfaf00d96ed7ab82f5ff48207a9d9ce0fd8547d30d89ef15cd0c584", "8278548fd4795c5fffa196334bd4ba379caaaa47aec6f70bb638518620bdb4d2", "e5986edf65e3975709cad7e50736f973529e537b3fb748023919b29e0c721b7f", "b8b59157290d069d79afcee6e168f4c42ec536c5e8f74d909062bd36dae55afd", "655a4feb0cc7f81d220b7d61d21a70b61da94430bf2e53361b9a601757378d20"]],
    ["ja", ["50f63fd21429a49f5011d1d4fa63f5cc302d104a8b259af377290fde16ba52ef", "7b82b68873c1b13761eb8132ad69684a30c38084b39bed292f65927e5b6c0edb", "b4de4e0b106a52de3a4dded629030085059e0cffb5fc03ca1186e3223fd087eb", "13c1bb4ba647c16d6a29b2a7b4aa8af6a60f16e07f8a8c2323c28333b86a68b9", "75dd64e084f9c07ad6428f1f44fc68a6b6e35f5bebb66058b28e38bff8eeb86f", "a5668a8684ae994d90d798f946710473c451b3f6e5beb55d4ee8222d705574a0"]],
    ["pt", ["e09ca3bb200c8a4848363138d0a8fb6478490886893f534d3793a0645e3d53ca", "72bcca5745d12dfad70ac07efdd12f73cafeacb70275cabf5d7ec7ff2754f23f", "fb9945597becf58752790021879e0354d92717e291920ad98445a0cc70e8dce7", "85b7e7fcc6cd0dcf52b8d919c8f3ed93514e1e547030e9b4c15f3bc6e939d446", "fd4ea7cd718e1b282f95c9e1466a228e3d9320600ce34852ae47d19aee73d4c0", "5a26ef2a71b0eb05dccdc2ff2be98da1f1bd190fc61023c669df104c120e808a"]],
    ["zh", ["98ec6b6ddf5b6b19ff74db96833aecf70959b08b293f2a55aa326fbf393d95ee", "c22c97fe317dfc8c0ddf60af0fe6717d549aae34809c1f5af4ee0c41ad1faae8", "d3eddeba0e324baee8c533c51e5d512667156cd57d25a0f8dd134c0f7d0b925e", "ccefd8bfeac481c7e14436db5bfba202cd9c65cd8737d5e75c103b2a42305ac0", "ceced825e3795d2a7628b12064818790799c2c7ccb3e79e8511ed345e1b48e6c", "9be0338373a8698b16acc5a7d528dfeba476da7a5389d986f891c4767c26eff8"]],
    ["en", ["20f3312afc4ac5442338859a70c9da196339321258cfeafde5819a5ad1a5b46b", "e01fa04d738a29bd65b1a401774791ee4b7a4d2c290f0c2d2897f31e42f71bac", "d25d6fc922f72c6bc0c0f703425ede8bbe8621307fc1d7076c79f5c82fdbd576"]],
    ["id", ["79ddc69abd1a455eb27e6e44fc5cd4962416479f435d40f94b334411ef150079", "7f8f47d139d08d6930a888ba02f9e948b6210ca5bdfacfdc4b908e47fcbef26c", "892136b54620fd49ddb45c97d0bc546e1dacb3dafeb3ae6c3377f42712d8b7c9"]],
    ["it", ["9ab3a0e5c1f84ac51e3c06e490610753e1e044263b10c978e048061809df1c75", "75d5ed0be0e4656bc96f3add875e3cc567f70dd04b10a753c1d9da8b42a2bb77", "7a024dcdec005c133e145343918f399ec07ff46102412fbcbcd691b48ce1baab"]],
    ["ko", ["355b8a743bfdabe3fe0c94c23e95e2ab32b57bcee5ac09dfc5f7a8da0317eb5a", "ef9f82eb17bb657502dfd1a22405e47d22e7dd0289f380bd732c0696a303b293", "13c93ea6dde143a03cb11530cdcce96dbf88939129f7bce39e3590556aa3deb0"]],
    ["nl", ["627fb6ddc9297e03d2a2c7d21945c048994e7fe3361d9277ed1877a76e326366", "b3d713de94bd5f18de72a52e2056df272448851ee95a4e8f5f616fb8c21088dc", "70f98e401949c12e9354b63677d5ce63a465284ad34084fcf645b19ed810c75b"]],
    ["pl", ["a0457664db01b4d835eff500f1ffedc49d104ecd2ff863e65724f8fd134e1005", "341d802b7a2e08a23c05d79afcbe8440ab5a36054d9d8c2bc0c97373e4093dc0", "9d5c56aa949eb79085fbf6c93c8a2875d3245236991b6718561b1fce272bf89a", "635ecb4a0b3d4d15b12f3a9177c3024291dd7acbc5ba3e383c60b3c999d5dada", "7d857efae81ff31d953132b54c36c64cf9a9002925ebf7cbc5d22d31ddec7b06"]],
    ["ru", ["485d9ff6b2593275179952b54fca8d60cc5a211e7309ff73dbe0ebdb46173e2a", "9c4288703a41b273a78d0f29a5face89c17dd1918e17b0b9ae95770a89228789", "209d7be59b73d46c6a4775d97e163c2afd2aca379ffce871b746b89b84898614"]],
    ["sw", ["23ea6a2ef0cbded1ab4a42c56110041887b89ce9de3f57564c07a0dcf8ff3f4d", "972f55d55ed7eb84fb01a1d67c292b924ce3c8339baeccc3d4e7a76ba29b5f8f", "bab6c96207773ca2c9bebfe189c4f830dee31128756a1bc3aa359c79bdf30046"]],
    ["th", ["ea1f11a0784fb4ad11452d2145cbd1122d47455db7e6bef05f0766b40d633061", "1e7247bf2e4d87aac4be35b019304f45785ca02e22361ace1a5bc18324bd7993", "21b1ef08172365b694cb850e6809d135bec809dd53ee277811592183e4d69b34"]],
    ["tr", ["c6c7717c724c330d442c15691c05584b134d42867d6ba2bfb9921817272dc296", "2cc2ec831603ef8fa7cfc14a21e1698cf2af48bd3c3b0ef37864e89946008786", "c5f34e43912e7c4b003f4e3b71d02d592d887477e904808f226a164b10836915"]],
    ["uk", ["47c02578876554f0a2a909cef71b62b46e56acd040681a60c6199b12890aa60f", "2020ae6baa8494c6fdbbed7fcdf89efbb86e1eac390733a4e9b7b63a4823da36", "4aa0bcefe466f0f06f954ea4f4532a1354a7f75b3f21ef7c35304b073ff89514"]],
    ["vi", ["2f9a5d88a90632f419e1d54328d6f3356a8c1c19bed3c72d866df0f11fde2038", "35f877265887f91d2c886e479d6982e137fafd04f533a2e2d1b764ef42b3d8dc", "734387fce0d5567d6bcaf46aa72f6c529ac7a54091cef185fba9cc3568720152"]],
    ["zh-TW", ["8bf6622304acd1f93c0527d4e3d4ee9ca72f93a6620a70d6563e6c129f2ec0cf", "9743986e03c07a419caf47faccd27fd365075f60e34d52ee1100f9fc2a372d6b", "3374ab29d2ee1fdcac9df3a6016c4ffd1590161121a5ad2095b3c69fd1518aa4"]],
  ]);
  let pending = null;
  let imported = null;
  let reading = 0;

  function selectedCatalogue() {
    const template = firmware?.selectedOptions?.[0]?.dataset.template ?? firmware?.value;
    if (template === "unavailable") fail("Choose a firmware version with a matching translation template.");
    if (template !== "stable") return catalogue();
    const stable = globalThis.LANGUAGE_STABLE_CATALOGUE;
    if (!stable) fail("The Stable language template could not load. Reload this page and try again.");
    return catalogue(stable);
  }

  function showError(message) {
    error.textContent = message;
    error.hidden = false;
  }

  function extraFontHelp(info) {
    if (info === globalThis.LANGUAGE_STABLE_CATALOGUE) {
      return "This pack needs the player's extra.font file. With the player connected over USB, use Gnarlyr Companion or run python3 tools/echo_sync.py from the firmware folder.";
    }
    return "This pack needs music fonts. Use Gnarlyr Companion or follow the steps at gnarlyr.com/fonts to install GNARLYR.FNT.";
  }

  function packSummary(pack) {
    return `${pack.name} · ${pack.code}${pack.rtl ? " · RTL" : ""} · ${pack.size.toLocaleString()} file bytes${pack.memory ? ` · ${pack.memory.toLocaleString()} bytes of player memory` : ""}`;
  }

  function invalidate() {
    reading++;
    pending = null;
    ready.hidden = true;
    download.disabled = true;
    error.hidden = true;
  }

  function saveFile(name, bytes, type) {
    const url = URL.createObjectURL(new Blob([bytes], {type}));
    const link = document.createElement("a");
    link.href = url;
    link.download = name;
    document.body.append(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
  }

  function trackBuilder(action, code) {
    try {
      document.dispatchEvent(new CustomEvent("gnarlyr:language-builder", {detail: {action, code}}));
    } catch { /* Analytics must not interrupt the editor. */ }
  }

  async function trackOfficialStarter(code, bytes) {
    const current = globalThis.LANGUAGE_CATALOGUE?.starter_sha256?.[code];
    const previous = officialPacks.get(code);
    if (!current && !previous) return;
    try {
      const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", bytes));
      const hash = Array.from(digest, byte => byte.toString(16).padStart(2, "0")).join("");
      if (current === hash || previous?.includes(hash)) trackBuilder("load-starter", code);
    } catch { /* Pack editing works without Web Crypto. */ }
  }

  async function readFile(file, limit) {
    if (!file) return null;
    if (file.size > limit) fail(`Choose a file smaller than ${limit.toLocaleString()} bytes.`);
    return new Uint8Array(await file.arrayBuffer());
  }

  form.addEventListener("input", invalidate);
  firmware?.addEventListener("change", () => {
    invalidate();
    imported = null;
    byId("pack-file").value = "";
    byId("translation-file").value = "";
    byId("inspection-result").hidden = true;
    byId("inspection-status").textContent = "";
    byId("edit-pack").disabled = true;
    byId("translation-status").textContent = "";
  });
  nameInput.addEventListener("input", () => {
    try {
      const id = selectedCatalogue().name_id;
      textInput.value = textInput.value.replace(new RegExp(`^${id}\\s*=.*$`, "m"), () => `${id} = ${nameInput.value}`);
    } catch {
      return;
    }
  });
  textInput.addEventListener("input", () => {
    try {
      const info = selectedCatalogue();
      const translations = parseTranslation(textInput.value, info);
      if (translations[info.name_id]) nameInput.value = translations[info.name_id];
    } catch {
      return;
    }
  });
  form.addEventListener("submit", event => {
    event.preventDefault();
    invalidate();
    try {
      const info = selectedCatalogue();
      const bytes = buildPack(codeInput.value.trim(), nameInput.value.trim(), textInput.value, info);
      const pack = inspectPack(bytes, info);
      pending = {bytes, code: pack.code};
      byId("pack-summary").textContent = packSummary(pack) + (pack.needs_extra_font ? `. ${extraFontHelp(info)}` : "");
      ready.hidden = false;
      download.disabled = false;
    } catch (problem) {
      showError(problem.message);
    }
  });
  download.addEventListener("click", () => {
    if (!pending) return;
    const {code, bytes} = pending;
    saveFile(`${code}.pack`, bytes, "application/octet-stream");
    trackBuilder("download-pack", code);
  });
  byId("download-template").addEventListener("click", () => {
    try {
      saveFile("language-template.txt", templateText(selectedCatalogue()), "text/plain;charset=utf-8");
    } catch (problem) {
      showError(problem.message);
    }
  });
  byId("translation-file").addEventListener("change", async event => {
    invalidate();
    const version = ++reading;
    try {
      const file = event.target.files[0];
      const bytes = await readFile(file, 262144);
      if (!bytes || version !== reading) return;
      const text = decode(bytes, "Translation file");
      const info = selectedCatalogue();
      const translations = parseTranslation(text, info);
      textInput.value = text;
      if (translations[info.name_id]) nameInput.value = translations[info.name_id];
      const suggested = file.name.replace(/\.txt$/i, "");
      if (!codeInput.value && /^[A-Za-z0-9-]{1,5}$/.test(suggested)) codeInput.value = suggested;
      byId("translation-status").textContent = `Imported ${file.name}. Review the language name and text, then build your pack.`;
    } catch (problem) {
      if (version === reading) showError(problem.message);
    }
  });
  byId("pack-file").addEventListener("change", async event => {
    const result = byId("inspection-result");
    const status = byId("inspection-status");
    const version = ++reading;
    imported = null;
    result.hidden = true;
    byId("edit-pack").disabled = true;
    status.textContent = "";
    try {
      const info = selectedCatalogue();
      const bytes = await readFile(event.target.files[0], info.file_limit);
      if (!bytes || version !== reading) return;
      const pack = inspectPack(bytes, info);
      imported = {pack, bytes};
      byId("inspection-summary").textContent = packSummary(pack);
      status.textContent = pack.needs_extra_font ? extraFontHelp(info) :
        "This pack matches the current template and the player's supported characters.";
      result.hidden = false;
      byId("edit-pack").disabled = false;
    } catch (problem) {
      if (version === reading) status.textContent = problem.message;
    }
  });
  byId("edit-pack").addEventListener("click", () => {
    if (!imported) return;
    const {pack, bytes} = imported;
    invalidate();
    codeInput.value = pack.code;
    nameInput.value = pack.name;
    textInput.value = selectedCatalogue().entries.map(entry => `${entry.id} = ${pack.texts[entry.id].replaceAll("\n", "\\n")}`).join("\n");
    byId("translation-status").textContent = "Pack loaded into the editor. Your original file is unchanged.";
    form.scrollIntoView({behavior: "auto", block: "start"});
    textInput.focus({preventScroll: true});
    void trackOfficialStarter(pack.code, bytes);
  });
  try {
    selectedCatalogue();
  } catch (problem) {
    form.querySelectorAll("button").forEach(button => { button.disabled = true; });
    showError(problem.message);
  }
})();
