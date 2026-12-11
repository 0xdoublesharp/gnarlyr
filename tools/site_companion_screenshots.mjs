// Capture the real companion with disposable sample music and player folders.
import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import { spawnSync } from "node:child_process";
import { createRequire } from "node:module";
import { dirname, join, resolve, sep } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { cp, mkdir, mkdtemp, readFile, readdir, realpath, rename, rm, statfs, writeFile } from "node:fs/promises";

const root = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const identity = JSON.parse(await readFile(join(root, "firmware/identity.json"), "utf8"));
const scratch = "/Volumes/Scratch/SnowskyEcho";
const args = process.argv.slice(2);
function option(name, fallback) {
  const index = args.indexOf(name);
  if (index < 0) return fallback;
  if (!args[index + 1] || args[index + 1].startsWith("--")) throw new Error(`Missing ${name} value`);
  return resolve(args[index + 1]);
}
const source = option("--source-root", resolve(root, "..", `${identity.id.toLowerCase()}-desktop`));
const configPath = option("--config", join(root, "tools/site_companion_screenshots.json"));
const config = JSON.parse(await readFile(configPath, "utf8"));
const siteAssets = join(root, "site/assets/companion");
const output = option("--output", siteAssets);
if (output !== siteAssets && !output.startsWith(scratch + sep))
  throw new Error("Capture output must be the Companion asset directory or under project Scratch");
const onlyScreens = [];
for (let i = 0; i < args.length; i++) {
  if (args[i] === "--only" && args[i + 1]) onlyScreens.push(args[++i]);
}
if (onlyScreens.length) config.screens = onlyScreens;
if (config.licensed_artwork) {
  const result = spawnSync("python3", [join(root, "tools/site_album_art.py"), ...(config.artwork_indices ?? []).map(String)], {
    encoding: "utf8", timeout: 180000, env: { ...process.env, PYTHONDONTWRITEBYTECODE: "1" },
  });
  assert.equal(result.status, 0, result.stderr);
  config.albums = JSON.parse(result.stdout);
}
assert.equal(config.version, 1);
assert(config.viewport.width >= 900 && config.viewport.width <= 1600);
assert(config.viewport.height >= 700 && config.viewport.height <= 1200);
const themeScreens = ["theme-store", "themes"];
const known = new Set(["library-dark", "library-light", "app-language", "sync-preview", "player-library", "player-library-review", "player-settings", "firmware-review", "languages", ...themeScreens, "mixtapes", "first-install", "recovery"]);
assert(config.screens.length && config.screens.every((name) => known.has(name)));
assert.equal(new Set(config.screens).size, config.screens.length);
assert(config.albums.length >= 2 && config.albums.length <= 12);
for (const album of config.albums) {
  for (const value of [album.artist, album.title, ...album.tracks]) {
    assert(typeof value === "string" && value.trim() && !/[\\/\0\r\n]/.test(value));
  }
  assert(album.tracks.length > 0 && album.tracks.length <= 8);
}
assert.equal(spawnSync("mount", { encoding: "utf8" }).stdout.includes(" on /Volumes/Scratch "), true, "Mount Scratch before capturing");
const checkSpace = async () => {
  const disk = await statfs(scratch);
  assert(disk.bavail * disk.bsize >= 1024 ** 3, "Capture needs its estimated 1 GiB of free working space");
};
await checkSpace();
const temporary = join(scratch, "tmp/site-companion");
await mkdir(temporary, { recursive: true });
const work = await mkdtemp(join(temporary, "run-"));
const env = { ...process.env, TMPDIR: work };
delete env.ELECTRON_RUN_AS_NODE;
let app, device, stock, unregisterTypescript;
const rendered = new Map();
try {
  if (!args.includes("--no-build")) {
    const result = spawnSync(process.execPath, [join(source, "tools/build.mjs")], {
      cwd: source, env, encoding: "utf8", timeout: 180000,
    });
    assert.equal(result.status, 0, `Companion build failed: ${result.error ?? ""}\n${result.stdout ?? ""}${result.stderr ?? ""}`);
  }
  await checkSpace();
  const require = createRequire(join(source, "package.json"));
  unregisterTypescript = require("tsx/esm/api").register({ tsconfig: false });
  const electron = require("electron");
  const { _electron } = require("playwright");
  const { deviceFixture } = await import(pathToFileURL(join(source, "tools/fixture.mjs")).href);
  const { imageLanguages, packBytes } = await import(pathToFileURL(join(source, "tests/language-fixture.ts")).href);
  const { stockFixture, installStockCommandMocks } = await import(pathToFileURL(join(source, "tools/stock-fixture.mjs")).href);
  const { installUiReply } = await import(pathToFileURL(join(source, "tools/ui-ipc-fixture.mjs")).href);
  device = await deviceFixture();
  await rename(device.volume, join(device.root, identity.name));
  device.volume = join(device.root, identity.name);
  await writeFile(device.image, imageLanguages(device.data));
  const music = join(work, "Music"), target = join(work, "Sync preview"), profile = join(work, "profile");
  for (const path of [music, target, profile]) await mkdir(path);
  for (const album of config.albums) {
    await checkSpace();
    const folder = join(music, album.artist, album.title);
    await mkdir(folder, { recursive: true });
    for (const [index, title] of album.tracks.entries()) {
      const artwork = album.cover ? ["-i", album.cover, "-map", "0:a", "-map", "1:v", "-c:v", "copy", "-disposition:v", "attached_pic"] : [];
      const result = spawnSync("ffmpeg", ["-v", "error", "-f", "lavfi", "-i", "anullsrc=r=44100:cl=stereo", ...artwork,
        "-t", String(180 + index * 30), "-c:a", "flac", "-threads", "1", "-metadata", `artist=${album.artist}`,
        "-metadata", `album=${album.title}`, "-metadata", `title=${title}`, "-metadata", `track=${index + 1}`,
        "-metadata", `date=${album.year ?? "2026"}`, join(folder, `${String(index + 1).padStart(2, "0")} ${title}.flac`)],
        { env, encoding: "utf8", timeout: 30000 });
      assert.equal(result.status, 0, result.stderr);
    }
  }
  const card = join(work, "GnarlySD");
  await mkdir(join(card, `${identity.data_directory}/lang`), { recursive: true });
  await writeFile(join(card, `${identity.data_directory}/lang/es.pack`), packBytes());
  await writeFile(join(profile, "library.json"), JSON.stringify({ version: 1, selected: [], theme: "dark", appLanguage: "en" }));
  app = await _electron.launch({ executablePath: electron, args: [join(source, ".build/app")],
    env: { ...env, [`${identity.id}_TEST_MODE`]: "1", [`${identity.id}_DISABLE_DISCOVERY`]: "1", [`${identity.id}_USER_DATA_DIR`]: profile, [`${identity.id}_BACKUP_DIR`]: join(work, "backups") }, timeout: 30000 });
  const page = await app.firstWindow();
  page.setDefaultTimeout(15000);
  const errors = [];
  page.on("pageerror", (error) => errors.push(error.message));
  await page.setViewportSize(config.viewport);
  const pick = (path) => app.evaluate(({ dialog }, path) => {
    dialog.showOpenDialog = async () => ({ canceled: false, filePaths: [path] });
  }, path);
  const shot = async (name) => {
    if (!config.screens.includes(name)) return;
    await page.mouse.move(0, 0);
    await page.evaluate(async () => {
      await document.fonts.ready;
      for (const animation of document.getAnimations()) {
        if (animation.effect?.getComputedTiming().iterations !== Infinity) animation.finish();
      }
    });
    assert.equal(await page.evaluate(() => document.documentElement.scrollWidth > innerWidth), false);
    rendered.set(`${name}.png`, await page.screenshot({ scale: "css", animations: "disabled" }));
  };
  const needs = (...names) => names.some((name) => config.screens.includes(name));
  await page.getByRole("button", { name: "Add music folder" }).waitFor();
  await pick(music);
  await page.getByRole("button", { name: "Add music folder" }).click();
  await page.waitForFunction((count) => document.querySelectorAll(".album-card").length === count, config.albums.length);
  if (config.albums.every((album) => album.cover)) {
    const covers = page.locator(".album-card img");
    await covers.last().waitFor({ state: "attached" });
    assert.equal(await covers.count(), config.albums.length);
    await covers.evaluateAll((images) => Promise.all(images.map((image) => {
      image.loading = "eager";
      return image.decode();
    })));
  }
  if (needs("library-dark", "library-light", "app-language", "sync-preview")) {
    await page.locator(".album-card").nth(0).click();
    await page.locator(".album-card").nth(1).click();
    await page.getByText("2 albums selected", { exact: true }).waitFor();
    await shot("library-dark");
    // Language and appearance live on the Companion Settings page.
    const spanish = JSON.parse(await readFile(join(source, "src/i18n/es.json"), "utf8"));
    const albums = (label) => page.getByRole("button", { name: label, exact: true }).click();
    await page.locator(".companion-settings-nav").click();
    const language = page.getByRole("combobox", { name: "App language", exact: true });
    await language.waitFor();
    assert.equal(await language.locator("option").count(), 14, "System preference and 13 bundled languages");
    await language.selectOption("es");
    await page.waitForFunction(() => document.documentElement.lang === "es");
    await albums(spanish.Albums);
    await page.getByText(spanish["{count} albums selected"].replace("{count}", "2"), { exact: true }).waitFor();
    await shot("app-language");
    await page.locator(".companion-settings-nav").click();
    await page.getByRole("combobox", { name: spanish["App language"], exact: true }).selectOption("en");
    await page.waitForFunction(() => document.documentElement.lang === "en");
    const appearance = async (label, theme) => {
      await page.locator(".companion-settings-nav").click();
      await page.getByRole("button", { name: label, exact: true }).click();
      await page.waitForFunction((theme) => document.documentElement.dataset.theme === theme, theme);
      await albums("Albums");
    };
    await appearance("Light", "light");
    await shot("library-light");
    await appearance("Dark", "dark");
    await pick(target);
    await page.getByRole("button", { name: "Copy music", exact: true }).click();
    await page.getByRole("dialog").waitFor();
    await shot("sync-preview");
    assert.deepEqual(await readdir(target), [], "Preview must not copy files");
    await page.keyboard.press("Escape");
    await page.getByRole("dialog").waitFor({ state: "hidden" });
  }
  if (needs(...themeScreens)) {
    await page.getByRole("button", { name: "Themes", exact: true }).click();
    const themeStore = page.getByRole("region", { name: "Theme Gallery" });
    await page.locator('.theme-store[aria-busy="false"]').waitFor();
    await themeStore.getByRole("heading", { name: "Vice 86", exact: true }).waitFor();
    // Decorative thumbnails have no image role and may be lazy-loaded.
    const thumbnails = themeStore.locator(".theme-card-screen img");
    await thumbnails.nth(2).waitFor({ state: "attached" });
    await thumbnails.evaluateAll((images) => Promise.all(images.map((image) => {
      image.loading = "eager";
      return image.decode();
    })));
    await shot("theme-store");
    await themeStore.getByRole("button", { name: "Preview Pocket Scope", exact: true }).click();
    const themePreview = page.getByRole("region", { name: "Theme preview" });
    await themePreview.getByRole("heading", { name: "Pocket Scope", exact: true }).waitFor();
    await themePreview.getByRole("img", { name: "RGB565 artwork" }).evaluate((image) => image.decode());
    await shot("themes");
  }
  if (needs("first-install", "recovery", "player-settings", "firmware-review", "languages")) {
    stock = await stockFixture();
    await app.evaluate(installStockCommandMocks, { tree: stock.tree, info: stock.info });
    const version = "1.0.0-beta.1";
    const tag = `v${version}`;
    const releases = "https://example.invalid/releases";
    await app.evaluate(installUiReply, {
      channel: "firmware:releases",
      reply: { value: [{
        id: tag, tag, version, title: `${identity.name} ${version}`,
        url: `${releases}/tag/${tag}`, prerelease: true, assetName: "ECHOECHO.img",
        downloadUrl: `${releases}/download/${tag}/ECHOECHO.img`,
      }] },
    });
    await page.getByRole("button", { name: "Your Echo", exact: true }).click();
    await page.getByRole("button", { name: `Installing ${identity.name} for the first time?` }).click();
    const firstInstall = page.locator('dialog[aria-labelledby="stock-wizard-title"]');
    await firstInstall.getByRole("button", { name: "Download and continue", exact: true }).waitFor();
    await shot("first-install");
    await firstInstall.getByRole("button", { name: `Close ${identity.name} setup wizard`, exact: true }).click();
    await firstInstall.waitFor({ state: "hidden" });
    await page.getByRole("button", { name: "Recover an Echo that won’t start", exact: true }).click();
    await page.locator(".recovery-panel").evaluate((element) => element.scrollIntoView({ block: "center" }));
    await shot("recovery");
    await page.getByRole("button", { name: "Recover an Echo that won’t start", exact: true }).click();
    await pick(device.volume);
    await page.getByRole("button", { name: "Choose player drive" }).click();
    await page.getByLabel("Brightness", { exact: false }).waitFor();
    await shot("player-settings");
    await pick(device.image);
    await page.getByRole("button", { name: "Choose firmware image" }).click();
    await page.getByText("Build a1b2c3d", { exact: false }).waitFor();
    await page.getByRole("button", { name: "Install firmware", exact: true }).click();
    await page.getByRole("dialog").waitFor();
    await shot("firmware-review");
    await page.keyboard.press("Escape");
    await page.getByRole("dialog").waitFor({ state: "hidden" });
    await page.getByRole("button", { name: "Languages", exact: true }).click();
    await pick(card);
    await page.getByRole("button", { name: "Choose microSD drive" }).click();
    // The installed firmware image is an advanced option on Languages.
    const reference = page.locator(".language-reference");
    await reference.waitFor();
    if (!(await reference.evaluate((details) => details.open))) await reference.getByText("Advanced", { exact: true }).click();
    await pick(device.image);
    await page.getByRole("button", { name: "Choose the firmware file currently on your Echo", exact: true }).click();
    await page.getByRole("button", { name: "Preview Español" }).waitFor();
    await page.getByRole("button", { name: "Languages", exact: true }).click();
    await page.getByRole("button", { name: "Preview Español" }).scrollIntoViewIfNeeded();
    await page.getByRole("button", { name: "Preview Español" }).click();
    await page.getByRole("dialog").waitFor();
    await shot("languages");
    await page.keyboard.press("Escape");
    await page.getByRole("dialog").waitFor({ state: "hidden" });
  }
  if (needs("player-library", "player-library-review", "mixtapes")) await cp(music, card, { recursive: true });
  if (needs("player-library", "player-library-review")) {
    await page.getByRole("button", { name: "Player library", exact: true }).click();
    await pick(card);
    await page.getByRole("button", { name: /^(Choose music drive|Change drive)$/ }).click();
    await page.getByRole("button", { name: "Prepare library", exact: true }).waitFor();
    await page.getByLabel("Preparation mode", { exact: true }).selectOption("full");
    await shot("player-library");
    await page.getByRole("button", { name: "Prepare library", exact: true }).click();
    await page.getByRole("dialog", { name: "Prepare player library", exact: true }).waitFor();
    await shot("player-library-review");
    await page.keyboard.press("Escape");
    await page.getByRole("dialog").waitFor({ state: "hidden" });
  }
  if (needs("mixtapes")) {
    await page.getByRole("button", { name: "Mixtapes", exact: true }).click();
    await pick(card);
    await page.getByRole("button", { name: /^(Choose music drive|Change music drive)$/ }).first().click();
    await page.getByRole("button", { name: "New mixtape", exact: true }).click();
    await page.getByLabel("Mixtape name", { exact: true }).fill("Night drive");
    await page.getByLabel("Mixtape format", { exact: true }).selectOption("45");
    for (const album of config.albums.slice(0, 3)) {
      await page.locator(".mix-source-tracks > div").filter({ hasText: `${album.artist} · ${album.title}` })
        .getByRole("button", { name: `Add ${album.tracks[0]}`, exact: true }).click();
    }
    await page.getByLabel("Side for track 3", { exact: true }).selectOption("B");
    await page.locator(".mix-drive").evaluate((element) => element.scrollIntoView({ block: "start" }));
    await shot("mixtapes");
  }
  assert.deepEqual(errors, []);
  assert.deepEqual(await readFile(join(device.volume, `${identity.data_directory}/settings.bin`)), device.settings);
  assert.equal((await readdir(device.volume)).some((name) => /\.img$/i.test(name)), false);
  assert.equal(rendered.size, config.screens.length);
  await mkdir(output, { recursive: true });
  assert.equal(await realpath(output), output, "Capture output must not use symlinks");
  for (const [name, data] of rendered) {
    const staged = join(output, ".capture-" + name);
    await writeFile(staged, data);
    await rename(staged, join(output, name));
  }
  console.log(JSON.stringify({ source, output, screens: [...rendered.keys()], viewport: config.viewport,
    sampleData: true, physicalPlayerAccess: false }));
} finally {
  if (app) await app.close();
  if (device) await rm(device.root, { recursive: true, force: true });
  if (stock) await stock.cleanup();
  if (unregisterTypescript) await unregisterTypescript();
  await rm(work, { recursive: true, force: true });
}
