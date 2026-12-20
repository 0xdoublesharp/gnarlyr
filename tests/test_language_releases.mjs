import assert from "node:assert/strict";
import { test } from "node:test";
import "../site/language-releases.js";

const { packsFor, feedback } = globalThis.LanguageReleases;
import { readFileSync } from "node:fs";
const identity = JSON.parse(readFileSync(new URL("../firmware/identity.json", import.meta.url)));
const repo = "/0x" + identity.manufacturer.toLowerCase() + "/" + identity.name.toLowerCase();
const base = "https://github.com" + repo + "/releases";
function release(tag, ...codes) {
  return {
    tag_name: tag,
    html_url: base + "/tag/" + tag,
    assets: codes.map(code => ({
      name: code + ".pack", digest: "sha256:" + "b".repeat(64),
      browser_download_url: base + "/download/" + tag + "/" + code + ".pack",
    })),
  };
}

test("translation fixes apply to one firmware and language, highest revision wins", () => {
  const feed = [
    release("languages-v1.0.2-r10", "pl", "en"),
    release("v1.0.2", "pl", "ru", "de"),
    release("languages-v1.0.2-r2", "pl"),
    release("v1.1.0-alpha.1", "pl"),
    release("languages-v1.1.0-alpha.1-r12", "pl"),
    release("v1.0.1", "pl"),
  ];
  const stable = packsFor("v1.0.2", feed, base);
  assert.deepEqual([...stable.keys()], ["pl", "ru"]);
  assert.equal(stable.get("pl").revision, 10);
  assert.equal(stable.get("ru").revision, 1);
  assert.equal(packsFor("v1.0.1", feed, base).get("pl").revision, 1);
  assert.equal(packsFor("v1.1.0-alpha.1", feed, base).get("pl").revision, 12);
  assert.equal(packsFor("v1.1.0", feed, base).size, 0);
});

test("a draft, unsigned correction, wrong path or external asset cannot replace a download", () => {
  const invalid = release("languages-v1.0.2-r2", "pl", "it", "ru", "zh-TW", "sw");
  invalid.assets[0].digest = null;
  invalid.assets[1].browser_download_url = "https://example.org/it.pack";
  invalid.assets[2].browser_download_url = base + "/download/v1.0.2/ru.pack";
  invalid.assets[3].size = 65536;
  invalid.assets[4].digest = "sha256:invalid";
  const feed = [invalid, {...release("languages-v1.0.2-r3", "pl"), draft:true},
    release("languages-v1.0.2-r1", "pl"), release("v1.0.2","pl")];
  const packs = packsFor("v1.0.2", feed, base);
  assert.equal(packs.size, 1);
  assert.equal(packs.get("pl").url, base + "/download/v1.0.2/pl.pack");
});

test("the issue form carries the language, translation revision and firmware tag", () => {
  const link = new URL(feedback(base,"v1.1.0-alpha.1","zh-TW",4));
  assert.equal(link.pathname,repo + "/issues/new");
  assert.equal(link.searchParams.get("template"),"site-issue.yml");
  assert.match(link.searchParams.get("details"), /v1\.1\.0-alpha\.1 · zh-TW · r4/);
});

test("the revision builder checks the original manifest and builds only reviewed translations", async () => {
  const { createHash } = await import("node:crypto");
  const { makeRevision } = await import("../tools/language_revision.mjs");
  await import("../site/language-catalog-stable.js");
  await import("../site/language-catalog.js");
  const template = Buffer.from(JSON.stringify(globalThis.LANGUAGE_STABLE_CATALOGUE));
  const sha = bytes => createHash("sha256").update(bytes).digest("hex");
  const manifest = {release: "1.0.2",files:{"language-catalog.json":{sha256:sha(template)}}};
  const translation = {file:"pl.txt",text:"STR_LANGUAGE_NAME = Polski\nSTR_ON = Wł."};
  const {tag, files} = makeRevision(manifest, template, 2, [translation]);
  assert.equal(tag, "languages-v1.0.2-r2");
  assert.deepEqual([...files.keys()], ["pl.pack","SHA256SUMS"]);
  const pack = files.get("pl.pack");
  assert.equal(files.get("SHA256SUMS"), sha(pack) + "  pl.pack\n");
  assert.equal(LanguagePacks.inspectPack(pack, LANGUAGE_STABLE_CATALOGUE).texts.STR_ON, "Wł.");
  assert.throws(() => LanguagePacks.inspectPack(pack, LANGUAGE_CATALOGUE));
  assert.throws(() => makeRevision(manifest, Buffer.from("{}"), 2, [translation]), /manifest/);
  assert.throws(() => makeRevision(manifest, template, 1, [translation]), /revision/);
  assert.throws(() => makeRevision(manifest, template, 2, [translation,translation]), /once/);
  assert.throws(() => makeRevision(manifest, template, 2, [{...translation,file:"en.txt"}]), /downloadable/);
});

async function openLanguages({ tags = [], player = "echo", pinned = "v1.0.1" }) {
  const { runInNewContext } = await import("node:vm");
  const source = readFileSync(new URL("../site/language-releases.js", import.meta.url), "utf8");
  const parse = tag => {
    const match = /^v(\d+)\.(\d+)\.(\d+)(?:-([\w.-]+))?$/.exec(tag);
    return match && {majorRaw: match[1], minorRaw: match[2], patchRaw: match[3],
      channel: match[4] ? match[4].split(".")[0] : "stable", suffix: match[4]};
  };
  const compareSemver = (a, b) => {
    const [left, right] = [parse(a), parse(b)];
    for (const part of ["majorRaw", "minorRaw", "patchRaw"]) {
      if (left[part] !== right[part]) return left[part] - right[part];
    }
    if (left.suffix === right.suffix) return 0;
    return !left.suffix ? 1 : !right.suffix ? -1 : left.suffix < right.suffix ? -1 : 1;
  };
  class Node extends EventTarget {
    constructor() {
      super();
      Object.assign(this, {dataset: {}, children: [], value: "", hidden: false, textContent: ""});
    }
    get selectedOptions() { return this.children.filter(({value}) => value === this.value); }
    replaceChildren(...nodes) { this.children = nodes; }
    append(...nodes) { this.children.push(...nodes); }
    setAttribute() {}
    removeAttribute(name) { delete this[name]; }
    querySelector() { return (this.grid ??= new Node()); }
    querySelectorAll() { return this.links ?? []; }
  }
  const nodes = new Map();
  const card = new Node();
  card.links = [{textContent: "Polski ↓", getAttribute: () => "packs/pl.pack"}];
  const tools = new Node();
  const document = Object.assign(new EventTarget(), {
    getElementById: id => nodes.get(id) ?? nodes.set(id, new Node()).get(id),
    querySelector: () => tools,
    querySelectorAll: () => [card],
    createElement: () => new Node(),
  });
  const upcoming = {targetVersion: "1.1.0-alpha"};
  const context = {document, Event, URL, URLSearchParams, Intl, location: {search: ""},
    Option: class { constructor(textContent, value) { Object.assign(this, {textContent, value, dataset: {}}); } },
    [identity.name.toLowerCase() + "Player"]: {get: () => player},
    [identity.name.toLowerCase() + "Releases"]: {parseVersionTag: parse, compareSemver,
      formatReleaseLabel: ({tag, channel}) => tag + (channel === "stable" ? " Stable" : " Preview"),
      assets: () => tags.map(tag => release(tag, "pl")), matchTargetAssets: () => true,
      config: {releasesUrl: base, targets: {echo: {upcoming, releases: {stable: {tag: pinned}, prerelease: null}}}}},
  };
  context.globalThis = context;
  runInNewContext(source, context);
  const firmware = nodes.get("language-firmware");
  return {
    tools, firmware, grid: card.grid,
    template: tag => firmware.children.find(({value}) => value === tag)?.dataset.template,
    labels: () => firmware.children.map(({textContent}) => textContent),
  };
}

test("releases after 1.1.0 keep the builder open and become the default", async () => {
  const page = await openLanguages({tags: ["v1.2.0", "v1.1.1", "v1.1.0", "v1.1.0-alpha.2", "v1.0.3", "v1.0.2"]});
  assert.equal(page.firmware.value, "v1.2.0");
  assert.equal(page.tools.hidden, false);
  for (const tag of ["v1.2.0", "v1.1.1", "v1.1.0", "v1.1.0-alpha.2"]) assert.equal(page.template(tag), "preview", tag);
  for (const tag of ["v1.0.3", "v1.0.2", "v1.0.1", "v1.0.0"]) assert.equal(page.template(tag), "stable", tag);
  assert.ok(page.labels().includes("v1.0.3 Stable · ECHO"));
  assert.ok(page.labels().includes("v1.1.0 Stable"));
  assert.ok(!page.labels().some(label => label.startsWith("v1.1.0-alpha ·")));
});

test("a player without a 1.0 build opens on its newest finished release", async () => {
  const mini = "echo-mini";
  const open = tags => openLanguages({tags, player: mini}).then(({firmware}) => firmware.value);
  assert.equal(await open(["v1.2.0-alpha.1", "v1.1.0", "v1.0.2"]), "v1.1.0");
  assert.equal(await open(["v1.1.0-alpha.2", "v1.1.0-alpha.1", "v1.0.2"]), "v1.1.0-alpha.2");
  assert.equal(await open(["v1.0.2"]), "v1.1.0-alpha");
});

test("a pinned release still lists its packs while the release feed is offline", async () => {
  for (const pinned of ["v1.0.1", "v1.1.0"]) {
    const page = await openLanguages({pinned});
    assert.equal(page.firmware.value, pinned);
    assert.equal(page.tools.hidden, false);
    assert.equal(page.grid.children[0].href, `${base}/download/${pinned}/pl.pack`);
  }
});

test("the upcoming preview is listed until something newer is out", async () => {
  const before = await openLanguages({tags: ["v1.0.2"]});
  assert.ok(before.labels().includes("Early Preview"));
  const after = await openLanguages({tags: ["v1.1.0", "v1.0.2"]});
  assert.ok(!after.labels().some(label => label.includes("alpha")));
});
