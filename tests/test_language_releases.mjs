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
