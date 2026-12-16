import { createHash } from "node:crypto";
import { mkdir, readFile, writeFile } from "node:fs/promises";
import { basename, join, resolve } from "node:path";
import { pathToFileURL } from "node:url";
import "../site/language-packs.js";

const sha256 = bytes => createHash("sha256").update(bytes).digest("hex");

export function makeRevision(manifest, catalogue, revision, translations) {
  if (!/^\d+\.\d+\.\d+(?:-[A-Za-z0-9.-]+)?$/.test(manifest.release) ||
      !/^[1-9]\d{0,7}$/.test(revision) || Number(revision) < 2 || !translations.length)
    throw new Error("Choose a firmware release, a revision starting at 2 and at least one translation.");
  if (manifest.files?.["language-catalog.json"]?.sha256 !== sha256(catalogue))
    throw new Error("The translation template does not match the firmware manifest.");
  const template = JSON.parse(catalogue.toString("utf8"));
  const files = new Map();
  const codes = new Set();
  for (const { file, text } of translations) {
    const code = /^([A-Za-z0-9-]{1,5})\.txt$/.exec(basename(file))?.[1];
    if (!code || /^(en|de|es|fr|ja|pt|zh|qps)$/i.test(code) || codes.has(code.toLowerCase()))
      throw new Error("Choose each downloadable language once, using its code as the filename.");
    codes.add(code.toLowerCase());
    const native = LanguagePacks.parseTranslation(text, template)[template.name_id];
    const pack = LanguagePacks.buildPack(code, native, text, template);
    LanguagePacks.inspectPack(pack, template);
    files.set(code + ".pack", pack);
  }
  files.set("SHA256SUMS", [...files].map(([file, bytes]) => sha256(bytes) + "  " + file + "\n").join(""));
  return { tag: "languages-v" + manifest.release + "-r" + revision, files };
}

if (process.argv[1] && pathToFileURL(resolve(process.argv[1])).href === import.meta.url) {
  const [source, revision, destination, ...paths] = process.argv.slice(2);
  if (!paths.length) throw new Error("Usage: node tools/language_revision.mjs RELEASE_DIR REVISION OUTPUT_DIR LANGUAGE.txt [...]");
  const manifest = JSON.parse(await readFile(join(source, "firmware.json"), "utf8"));
  const template = await readFile(join(source, "language-catalog.json"));
  const translations = await Promise.all(paths.map(async file => ({file, text: await readFile(file, "utf8")})));
  const {tag, files} = makeRevision(manifest, template, revision, translations);
  const directory = join(destination, tag);
  await mkdir(destination, { recursive: true });
  await mkdir(directory);
  for (const [name, bytes] of files) await writeFile(join(directory, name), bytes, { flag: "wx" });
  console.log(directory);
}
