import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

const studio = new URL('../site/studio/', import.meta.url);
const identity = JSON.parse(readFileSync(new URL('../firmware/identity.json', import.meta.url), 'utf8'));
const root = fileURLToPath(new URL('../', import.meta.url));
const scratch = '/Volumes/Scratch/SnowskyEcho/tmp/theme-studio';
function resolvePython() {
  if (process.env.THEME_STUDIO_PYTHON) return process.env.THEME_STUDIO_PYTHON;
  const candidates = [
    process.env.ECHO_VENV && join(process.env.ECHO_VENV, 'bin/python'),
    process.env.ECHO_VENV,
    join(root, 'firmware/.venv/bin/python'),
    `/Volumes/Scratch/SnowskyEcho/tools/${identity.name.toLowerCase()}-python314/bin/python`,
  ];
  for (const candidate of candidates) {
    if (!candidate) continue;
    try {
      if (statSync(candidate).isFile()) return candidate;
    } catch { /* Try the next candidate. */ }
  }
  return 'python3';
}
const python = resolvePython();
const validator = join(root, 'firmware/tools/theme_pack.py');

function temporaryDirectory() {
  assert.ok(existsSync('/Volumes/Scratch'), 'Mount Scratch before these checks');
  mkdirSync(scratch, { recursive: true });
  return mkdtempSync(join(scratch, 'studio-codec-'));
}

const codec = () => import(new URL('gtheme-codec.js', studio));

const galleryFixture = JSON.parse(readFileSync(new URL('../site/themes-catalog.json', import.meta.url)));
const galleryListing = galleryFixture.themes[0];
const galleryRepo = readFileSync(new URL('../site/themes.html', import.meta.url), 'utf8')
  .match(/https:\/\/github\.com\/([^"]+)\/tree\/main\/examples\/themes/)[1];
const galleryRaw = new URL(`https://raw.githubusercontent.com/${galleryRepo}/main/`);

test('Palette size sorting keeps every role while color browsing groups the swatches on each card', async () => {
  const { readPalette } = await codec();
  const { paletteColors, paletteRegions } = await import(new URL('gallery-filters.js', studio));
  const { palette } = JSON.parse(readFileSync(new URL(`../examples/themes/${galleryListing.id}/theme.json`, import.meta.url)));
  const colors = paletteColors(readPalette(palette), galleryListing.swatches);
  assert.ok(colors.size > galleryListing.swatches.length);
  assert.deepEqual([...paletteColors(undefined, ['#FF0000', '#ff0000', 'invalid'])], ['#ff0000']);
  assert.deepEqual(paletteRegions(['#eef2ff', '#fff6ff', '#ffffff']), new Set(['White']));
  assert.deepEqual(paletteRegions(['#080e1a', '#81828a']), new Set(['Black', 'Gray']));
  assert.deepEqual(paletteRegions(['#ff0010', '#ff1000']), new Set(['Red']));
  assert.deepEqual(paletteRegions(['#ff9900', '#ff9901']), new Set(['Orange', 'Yellow']));
  assert.deepEqual(paletteRegions([]), new Set());
});

test('Gallery range counts respect text, tag, category and player filters and count each theme once', async () => {
  const { galleryResults, paletteRegions } = await import(new URL('gallery-filters.js', studio));
  const sample = { categoryIds: ['arcade'], tags: ['Neon'], keywords: 'arcade racer', screens: ['480x222'] };
  const blue = { ...sample, regions: paletteRegions(['#384dff', '#2255ee']) };
  const teal = { ...sample, regions: paletteRegions(['#00ffd5']) };
  const both = { ...sample, regions: paletteRegions(['#1111ff', '#00eeee']) };
  const filters = { category: 'arcade', tag: 'Neon', terms: ['racer'], player: 'echo', fullArtwork: true,
    selectedColors: ['Blue', 'Teal'] };
  const entries = [blue, teal, both, { ...blue, tags: [] }, { ...blue, categoryIds: [] },
    { ...blue, keywords: '' }, { ...blue, screens: ['320x240'] }];
  const any = galleryResults(entries, filters);
  assert.deepEqual([...any.visible], [blue, teal, both]);
  assert.deepEqual(Object.fromEntries(any.counts), { Blue: 2, Teal: 2 });
  const all = galleryResults(entries, { ...filters, matchAll: true });
  assert.deepEqual([...all.visible], [both]);
  assert.deepEqual(Object.fromEntries(all.counts), { Blue: 1, Teal: 1 });
  assert.equal(galleryResults(entries, { ...filters, selectedColors: ['Red'] }).visible.size, 0);
  assert.equal(galleryResults(entries, { ...filters, selectedColors: [] }).visible.size, 3);
});

test('The gallery groups new players by artwork fit even when they share a screen size', async (t) => {
  const players = [
    { id: 'one', name: 'Wide', screen: { width: 480, height: 222 } },
    { id: 'two', name: 'Wide II', screen: { width: 480, height: 222 } },
    { id: 'three', name: 'Small', screen: { width: 320, height: 170 } },
  ];
  const configKey = `${identity.id}_PLAYERS_CONFIG`;
  const before = globalThis[configKey];
  t.after(() => {
    if (before === undefined) delete globalThis[configKey];
    else globalThis[configKey] = before;
  });
  globalThis[configKey] = { players };
  const { playerSupport } = await import(new URL('gallery-filters.js?profiles', studio));
  assert.deepEqual(playerSupport(['480x222']), { full: ['Wide', 'Wide II'], shared: ['Small'] });
  assert.deepEqual(playerSupport([]), { full: ['Wide', 'Wide II', 'Small'], shared: [] });
  assert.deepEqual(playerSupport(undefined), { full: [], shared: [] });
});

test('Gallery sort reverses the requested field and keeps unknown dates last', async () => {
  const { sortThemes } = await import(new URL('gallery-filters.js', studio));
  const entries = [
    { id: 'a', name: 'Channel 10', added: '2026-11-28', creator: 'Alpha', colors: new Set([0, 1]) },
    { id: 'b', name: 'Channel 2', added: '2026-11-26', creator: 'Zulu', colors: new Set([0]) },
    { id: 'c', name: 'Channel 3', creator: 'Lima', colors: new Set([0, 1, 2]) },
  ];
  const order = (sort) => sortThemes(entries, sort).map(({ id }) => id).join('');
  for (const [sort, expected] of Object.entries({
    catalog: 'abc', 'name-asc': 'bca', 'name-desc': 'acb', 'added-asc': 'bac', 'added-desc': 'abc',
    'creator-asc': 'acb', 'creator-desc': 'bca', 'colors-asc': 'bac', 'colors-desc': 'cab',
  })) assert.equal(order(sort), expected, sort);
});

test('Gallery editions follow the active track and the listed players decide full artwork', async () => {
  const { matchesFilters, playerFit, playerSupport, trackEditions } = await import(new URL('gallery-filters.js', studio));
  const classic = 'a'.repeat(64);
  const animated = 'b'.repeat(64);
  const editions = [
    { track: '1.0', label: 'Classic', sha256: classic }, { track: '1.1', label: 'Animated', sha256: animated },
    { track: '1.2', label: 'Animated', sha256: animated }, { track: '1.3', label: 'Broken', sha256: 'nope' },
  ];
  assert.deepEqual(trackEditions(editions, '1.0').map(({ label }) => label), ['Classic']);
  assert.deepEqual(trackEditions(editions, '1.1').map(({ label }) => label), ['Animated']);
  assert.deepEqual(trackEditions(editions, '0.9'), []);
  // All players: each pack file once, newest track first.
  assert.deepEqual(trackEditions(editions).map(({ track }) => track), ['1.2', '1.0']);
  assert.deepEqual(trackEditions(undefined, '1.0'), []);
  assert.equal(playerFit(['480x222'], 'echo-mini', ['echo-mini']), 'full');
  assert.equal(playerFit([], 'echo', ['echo-mini']), 'shared');
  assert.deepEqual(playerSupport(['480x222'], ['echo', 'fosi-neo']).shared, ['ECHO MINI']);
  const entry = { keywords: '', categoryIds: [], tags: [], screens: ['480x222'], players: ['fosi-neo'] };
  assert.equal(matchesFilters(entry, { terms: [], player: 'fosi-neo', fullArtwork: true }), true);
  assert.equal(matchesFilters(entry, { terms: [], player: 'echo', fullArtwork: true }), false);
});

test('Gallery filters distinguish shared art from full themes for each player', async () => {
  const { matchesFilters, playerFit } = await import(new URL('gallery-filters.js', studio));
  const echo = ['480x222'];
  const mini = ['320x170'];
  const neo = ['320x240'];
  assert.equal(playerFit(echo, 'echo'), 'full');
  assert.equal(playerFit(echo, 'echo-mini'), 'shared');
  assert.equal(playerFit(mini, 'echo-mini'), 'full');
  assert.equal(playerFit([], 'echo-mini'), 'full');
  assert.equal(playerFit(undefined, 'echo-mini'), undefined);
  assert.equal(playerFit(echo, 'fosi-neo'), 'shared');
  assert.equal(playerFit(neo, 'fosi-neo'), 'full');
  assert.equal(playerFit([], 'fosi-neo'), 'full');
  const entry = { keywords: 'phosphor', categoryIds: [], tags: [], colors: new Set(), screens: echo };
  const filters = { terms: ['phosphor'], player: 'echo-mini', selectedColors: [] };
  assert.equal(matchesFilters(entry, filters), true);
  assert.equal(matchesFilters(entry, { ...filters, fullArtwork: true }), false);
  assert.equal(matchesFilters({ ...entry, screens: mini }, { ...filters, fullArtwork: true }), true);
  assert.equal(matchesFilters({ ...entry, screens: undefined }, filters), false);
});

test('the theme gallery uses the repository catalog, previews and Studio sources', async (t) => {
  const listing = { ...galleryListing, downloadUrl: 'themes/packs/new.gtheme' };
  const manifest = readFileSync(new URL(`../examples/themes/${listing.id}/theme.json`, import.meta.url), 'utf8');
  const requests = [];
  t.mock.method(globalThis, 'fetch', async (url) => {
    requests.push(String(url));
    return String(url).endsWith('/theme.json')
      ? new Response(manifest)
      : Response.json({ ...galleryFixture, themes: [listing] });
  });
  const { fetchCatalog, fetchManifest } = await import(new URL('catalog.js?repository', studio));
  const catalog = await fetchCatalog();
  assert.equal(catalog.fromRepository, true);
  const [theme] = catalog.themes;
  assert.equal(theme.previewUrl, new URL(`site/${listing.previewUrl}`, galleryRaw).href);
  assert.equal(theme.downloadUrl, new URL(`site/${listing.downloadUrl}`, galleryRaw).href);
  const source = await fetchManifest(theme);
  assert.equal(source.manifest.palette.length, 20);
  assert.deepEqual(requests, [
    new URL('site/themes-catalog.json', galleryRaw).href,
    new URL(`examples/themes/${listing.id}/theme.json`, galleryRaw).href,
  ]);
});

test('the published catalog remains usable when GitHub is unavailable', async (t) => {
  const requests = [];
  t.mock.method(globalThis, 'fetch', async (url) => {
    requests.push(String(url));
    return String(url).startsWith('https:')
      ? new Response(null, { status: 503 })
      : Response.json(galleryFixture);
  });
  const { fetchCatalog } = await import(new URL('catalog.js?fallback', studio));
  const [catalog, concurrent] = await Promise.all([fetchCatalog(), fetchCatalog()]);
  assert.equal(catalog, concurrent);
  assert.equal(catalog.fromRepository, false);
  assert.equal(catalog.themes[0].previewUrl, new URL(`../${galleryListing.previewUrl}`, studio).href);
  assert.equal(catalog.themes[0].downloadUrl, galleryListing.downloadUrl);
  assert.deepEqual(requests, [
    new URL('site/themes-catalog.json', galleryRaw).href,
    new URL('../themes-catalog.json', studio).href,
  ]);
});

test('a failed gallery fetch can be retried and untrusted fields do not become links', async (t) => {
  const payload = {
    ...galleryFixture,
    creators: [{ ...galleryFixture.creators[0], url: 'javascript:void(0)' }],
    themes: [{ ...galleryListing, previewUrl: 'https://example.invalid/image.png',
      sha256: undefined, source: 'studio/examples/another-theme/theme.json' }],
  };
  const fetch = t.mock.method(globalThis, 'fetch', async () => new Response(null, { status: 503 }));
  const { fetchCatalog } = await import(new URL('catalog.js?retry', studio));
  await assert.rejects(fetchCatalog(), /unavailable/i);
  fetch.mock.mockImplementation(async () => Response.json(payload));
  const { themes: [theme], creators: [creator] } = await fetchCatalog();
  assert.equal(creator.url, undefined);
  assert.equal(theme.previewUrl, undefined);
  assert.equal(theme.downloadUrl, undefined);
  assert.equal(theme.manifestUrl, undefined);
});

const theme = {
  id: 'ffccabcd-2000-4000-8000-000000000001', base: 'neon', horizon: true, header_rule: false,
  name: '夏のテープ', author: 'Test creator', version: '1.2.65535', licence: 'CC0-1.0',
  homepage: 'https://example.org/', gallery: '',
  palette: Uint16Array.from({ length: 20 }, (_, n) => n * 3217),
};

function asset(slot, width, height, options = {}) {
  const pixels = Uint16Array.from({ length: width * height }, (_, n) =>
    options.photo ? ((n * 79) ^ (n >> 1)) & 65535 : [0, 0xffdf, 0xffdf, 0xffdf, 0x0324][(n >> 4) % 5]);
  const alpha = new Uint8Array(pixels.length).fill(15);
  if (slot.startsWith('icon_')) alpha.set([0, 1, 2, 7, 14, 15]);
  const { photo, ...metadata } = options;
  return { slot, width, height, orientation: 'landscape', text_size: 'any', codec: 'indexed', pixels, alpha, ...metadata };
}

test('one pack retains three native panels and both complete power sequences', async () => {
  const { encodeTheme, decodeTheme } = await codec();
  const home = [asset('home', 480, 222), asset('home', 320, 170), asset('home', 320, 240)];
  const frames = ['on', 'off'].flatMap((direction) => Array.from({ length: 8 },
    (_, n) => asset(`power_${direction}_0${n}`, 160, 96, { orientation: 'any' })));
  const pack = (assets) => encodeTheme({ ...theme, assets }).bytes;
  const bytes = pack([...home, ...frames]);
  const decoded = decodeTheme(bytes);
  assert.deepEqual(decoded.assets.slice(0, 3).map((item) => item.height), [222, 170, 240]);
  assert.deepEqual(decoded.assets.slice(3).map((item) => item.slot), frames.map((item) => item.slot));
  assert.deepEqual(encodeTheme(decoded).bytes, bytes);
  assert.throws(() => pack([...home, home[2]]), /duplicate/i);
  assert.throws(() => pack(frames.slice(1)), /complete sequences/i);
  assert.throws(() => pack([{ ...frames[0], width: 159 }, ...frames.slice(1)]), /dimensions/i);
  assert.throws(() => pack([{ ...frames[0], codec: 'lossless' }, ...frames.slice(1)]), /indexed/i);
  assert.throws(() => pack([asset('list', 8, 8, { tile: true }), asset('list', 320, 170)]), /duplicate/i);
});

test('Studio downsamples fine texture before encoding native landscape artwork', async () => {
  const { readManifestAssets } = await import(new URL('asset-io.js', studio));
  const { encodePng } = await import(new URL('png.js', studio));
  const source = asset('home', 960, 444);
  source.pixels = Uint16Array.from(source.pixels, (_, i) =>
    (Math.floor(i / source.width) + i % source.width) % 2 ? 0xffff : 0);
  const file = await encodePng(source);
  const [image] = await readManifestAssets({
    assets: [{ file: 'photo.png', slot: 'home', orientation: 'landscape', codec: 'lossless' }],
  }, async () => file);
  assert.deepEqual([image.width, image.height], [480, 222]);
  const { encodeTheme, decodeTheme } = await codec();
  const [decoded] = decodeTheme(encodeTheme({ ...theme, assets: [image] }).bytes).assets;
  const middle = decoded.pixels[111 * 480 + 240];
  const { channels } = await import(new URL('art-codec.js', studio));
  const [red, green, blue] = channels(middle);
  assert.ok(red >= 15 && red <= 16 && green >= 31 && green <= 32 && blue >= 15 && blue <= 16,
    'alternating pixels average to mid-grey');
});

test('artwork upload smooths enlargement and preserves the pixels of native art and tiles', async () => {
  const { artworkPixels } = await import(new URL('asset-io.js', studio));
  const { encodePng } = await import(new URL('png.js', studio));
  const source = asset('cassette_label', 2, 1);
  source.pixels.set([0xf800, 0x001f]);
  const small = await encodePng(source);
  const label = await artworkPixels(small, { slot: 'cassette_label', orientation: 'any' });
  assert.deepEqual([label.width, label.height], [160, 48]);
  assert.equal(label.pixels[24 * 160], 0xf800);
  assert.equal(label.pixels[24 * 160 + 159], 0x001f);
  const center = label.pixels[24 * 160 + 80];
  assert.ok(center >>> 11 > 0 && (center & 31) > 0, 'red and blue blend through the center');
  const exact = await artworkPixels(await encodePng(label), { slot: 'cassette_label', orientation: 'any' });
  assert.deepEqual(exact, label);
  const tile = await artworkPixels(small, { slot: 'list', orientation: 'any', tile: true });
  assert.deepEqual([tile.width, tile.height, tile.tile], [2, 1, true]);
  assert.deepEqual(tile.pixels, source.pixels);
  const oversized = await encodePng(asset('home', 4097, 1));
  await assert.rejects(artworkPixels(oversized, { slot: 'home', orientation: 'landscape' }), /dimensions/);
  source.alpha[0] = 0;
  const transparent = await encodePng(source);
  await assert.rejects(artworkPixels(transparent, { slot: 'cassette_label', orientation: 'any' }), /solid background/);
});

const styles = [
  { kind: 'scene', target: 'horizon', value: 75 },
  { kind: 'scene', target: 'sun_radius', value: 35 },
  { kind: 'scene', target: 'slats', value: 8 },
  { kind: 'scene', target: 'floor_lines', value: 10 },
  { kind: 'scene', target: 'rays', value: 16 },
  { kind: 'scene', target: 'pulse', value: 1 },
  { kind: 'wait_frame_ms', target: 'time', value: 500 },
  { kind: 'now_playing', target: 'align', value: 1 },
  { kind: 'now_playing', target: 'progress_height', value: 8 },
];

test('browser encoder round-trips each v2 asset through the Python CLI', async () => {
  const { encodeTheme, decodeTheme } = await codec();
  const { blend565 } = await import(new URL('art-codec.js', studio));
  const cases = [
    ['palette', []],
    ['indexed', [asset('now_playing', 480, 222, { photo: true })]],
    ['lossless', [asset('home', 480, 222, { codec: 'lossless', photo: true }),
      asset('splash', 222, 480, { codec: 'lossless', orientation: 'portrait' })]],
    ['tile', [asset('list', 17, 23, { orientation: 'any', tile: true })]],
    ['cassette', [asset('cassette_label', 160, 48, { orientation: 'any' })]],
    ['icons', [asset('icon_music', 20, 20, { photo: true }),
      asset('icon_play', 14, 14, { codec: 'lossless', text_size: 'large' }),
      asset('icon_bolt', 9, 14)]],
    ['style', [], styles],
  ];
  const dir = temporaryDirectory();
  try {
    for (const [label, assets, style = []] of cases) {
      const packed = encodeTheme({ ...theme, assets, style });
      const path = join(dir, label + '.gtheme');
      writeFileSync(path, packed.bytes);
      const info = JSON.parse(execFileSync(python, [validator, '--check', path]));
      assert.equal(info.name, theme.name, label);
      assert.equal(info.assets.length, assets.length, label);
      const decoded = decodeTheme(packed.bytes);
      assert.deepEqual(decoded.palette, theme.palette, label);
      assert.deepEqual(decoded.style, style, label);
      assert.deepEqual(encodeTheme(decoded).bytes, packed.bytes, label);
      if (assets.length) {
        const source = [
          'import struct, sys',
          'sys.path.insert(0, "firmware/tools")',
          'from theme_pack import art_codec, check',
          'data = open(sys.argv[1], "rb").read()',
          'for a in check(data)["assets"]:',
          '    w, h, at, n = (a[k] for k in ("width", "height", "offset", "bytes"))',
          '    rows = art_codec.decode(data[at:at+n], w, h, [[0x31C7]*w for _ in range(h)])',
          '    for row in rows: sys.stdout.buffer.write(struct.pack("<" + "H"*w, *row))',
        ].join('\n');
        const reference = execFileSync(python, ['-c', source, path], { cwd: root });
        let at = 0;
        for (const { pixels, alpha } of decoded.assets) {
          for (let i = 0; i < pixels.length; i++, at += 2) {
            assert.equal(blend565(0x31c7, pixels[i], alpha[i]), reference.readUInt16LE(at), label);
          }
        }
        assert.equal(at, reference.length);
      }
      for (const [index, original] of assets.entries()) {
        if (original.codec === 'lossless') {
          const decodedAsset = decoded.assets[index];
          assert.deepEqual(decodedAsset.alpha, original.alpha, label);
          for (let pixel = 0; pixel < original.pixels.length; pixel++) {
            if (original.alpha[pixel]) assert.equal(decodedAsset.pixels[pixel], original.pixels[pixel], label);
          }
        }
      }
    }
    const reference = join(dir, 'reference.gtheme');
    execFileSync(python, [validator, join(root, 'examples/themes/pocket-scope'), '--output', reference]);
    const original = readFileSync(reference);
    const decoded = decodeTheme(original);
    assert.equal(decoded.name, 'Pocket Scope');
    assert.equal(decoded.assets.length, 9);
    assert.deepEqual(encodeTheme(decoded).bytes, new Uint8Array(original));
    decoded.assets[0].pixels[0] ^= 0xffff;
    assert.notDeepEqual(encodeTheme(decoded).bytes, new Uint8Array(original));
  } finally {
    rmSync(dir, { recursive: true });
  }
});

test('invalid metadata, transparency, Now Playing codecs, and corrupt packets are rejected', async () => {
  const { encodeTheme, decodeTheme, crc32 } = await codec();
  assert.throws(() => encodeTheme({ ...theme, name: '🎵'.repeat(8) }), /31 UTF-8 bytes/);
  assert.throws(() => encodeTheme({ ...theme, name: '\ud800' }), /UTF-8/);
  assert.throws(() => encodeTheme({ ...theme, assets: [asset('now_playing', 480, 222, { codec: 'lossless' })] }), /indexed/);
  assert.throws(() => encodeTheme({ ...theme, assets: [asset('splash', 222, 480)] }), /dimensions/);
  const tile = asset('list', 1, 1, { tile: true });
  const { bytes } = encodeTheme({ ...theme, assets: [tile] });
  bytes[bytes.length - 1] = 255;
  assert.throws(() => decodeTheme(bytes), /CRC/);
  new DataView(bytes.buffer).setUint32(12, crc32(bytes, 12, 16), true);
  assert.throws(() => decodeTheme(bytes), /index/);
  tile.alpha[0] = 3;
  assert.throws(() => encodeTheme({ ...theme, assets: [tile] }), /opaque/);
});

test('60-character links preserve all colors, both flags, and every style override', async () => {
  const { encodeThemeLink, decodeThemeLink } = await import(new URL('theme-link.js', studio));
  for (const style of [[], styles, [styles[2], styles.at(-1)]]) {
    const link = encodeThemeLink({ ...theme, style });
    assert.match(link, /^[A-Za-z0-9_-]{60}$/);
    assert.deepEqual(decodeThemeLink(link), { palette: theme.palette, base: theme.base, horizon: true, header_rule: false, style });
  }
  assert.throws(() => decodeThemeLink('_'.repeat(60)));
});

test('quadratic luminance matches the firmware Python reference across every RGB565 color', async () => {
  const { luminance, contrastRatio } = await import(new URL('player-renderer.js', studio));
  const source = [
    'import struct, sys',
    'sys.path.insert(0, "firmware/tools")',
    'from theme_pack import luminance',
    'sys.stdout.buffer.write(struct.pack("<65536H", *(luminance(c) for c in range(65536))))',
  ].join('\n');
  const reference = execFileSync(python, ['-c', source], { cwd: root });
  for (let color = 0; color < 65536; color++) assert.equal(luminance(color), reference.readUInt16LE(color * 2));
  assert.equal(contrastRatio(0, 0), 1);
  assert.equal(contrastRatio(65535, 0), (65025 + 3251) / 3251);
});

test('PNG import and source ZIP export preserve straight RGB565 and alpha through Pillow', async () => {
  const { encodePng, decodePng } = await import(new URL('png.js', studio));
  const { sourceZip } = await import(new URL('asset-io.js', studio));
  const { encodeTheme, decodeTheme } = await codec();
  const dir = temporaryDirectory();
  try {
    const { pixels, alpha, width, height } = asset('icon_music', 20, 20, { photo: true });
    pixels[0] = 0;
    const image = { pixels, alpha, width, height };
    const png = await encodePng(image);
    assert.deepEqual(await decodePng(png, (w, h) => w === 20 && h === 20, false), image);
    await assert.rejects(decodePng(png, () => true, true), /solid background/);

    const zip = await sourceZip({ ...theme, assets: [
      { ...image, slot: 'icon_music', orientation: 'any', text_size: 'any', codec: 'lossless' },
      asset('list', 11, 10, { tile: true, orientation: 'any' }),
    ] }, 'test-theme');
    const archive = join(dir, 'theme.zip');
    writeFileSync(archive, new Uint8Array(await zip.arrayBuffer()));
    execFileSync(python, ['-m', 'zipfile', '-e', archive, dir]);
    const result = join(dir, 'source.gtheme');
    execFileSync(python, [validator, join(dir, 'test-theme'), '--output', result]);
    const pack = decodeTheme(readFileSync(result));
    assert.deepEqual(pack.assets[0].pixels, pixels);
    assert.deepEqual(pack.assets[0].alpha, alpha);
    assert.equal(pack.assets[1].tile, true);
    assert.deepEqual(decodeTheme(encodeTheme(pack).bytes).palette, theme.palette);

    const palettePNG = join(dir, 'indexed-alpha.png');
    execFileSync(python, ['-c', [
      'from PIL import Image',
      'import sys',
      'im = Image.new("P", (4, 1))',
      'im.putpalette([1, 2, 3, 9, 17, 25, 241, 15, 133, 193, 232, 17])',
      'im.putdata([0, 1, 2, 3])',
      'im.save(sys.argv[1], bits=2, transparency=bytes([0, 17, 128, 255]))',
    ].join('\n'), palettePNG]);
    const samples = await decodePng(new Blob([readFileSync(palettePNG)]), () => true, false);
    const { rgb565 } = await import(new URL('art-codec.js', studio));
    assert.deepEqual([...samples.pixels], [0, rgb565(9, 17, 25), rgb565(241, 15, 133), rgb565(193, 232, 17)]);
    assert.deepEqual([...samples.alpha], [0, 1, 8, 15]);

    const corrupted = new Uint8Array(await png.arrayBuffer());
    corrupted[corrupted.length - 1] ^= 1;
    await assert.rejects(decodePng(new Blob([corrupted]), () => true, false), /checksum/);
  } finally {
    rmSync(dir, { recursive: true });
  }
});

test('renderer clips artwork to the native regions and measures contrast against real art pixels', async () => {
  const { renderPlayer, roleAt } = await import(new URL('player-renderer.js', studio));
  const base = {
    ...theme, palette: Uint16Array.from({ length: 20 }, () => 0), style: [],
    assets: [asset('home', 480, 222), asset('home', 222, 480, { orientation: 'portrait' }),
      asset('list', 2, 2, { orientation: 'any', tile: true }), asset('now_playing', 480, 222)],
  };
  for (const art of base.assets) art.pixels.fill(65535);
  base.palette[1] = base.palette[2] = base.palette[7] = base.palette[10] = 65535;
  base.palette[8] = 0xa412;
  const landscape = renderPlayer(base);
  assert.deepEqual([landscape.width, landscape.height], [480, 222]);
  assert.equal(landscape.pixels[1], base.palette[8]);
  assert.equal(landscape.pixels[91 * 480 + 250], 65535);
  assert.equal(landscape.pixels[91 * 480 + 479], base.palette[18]);
  assert.equal(roleAt(landscape, 41, 45), 'selection_text');
  assert.equal(landscape.labels.find(({ value }) => value === 'Music').low, 0);
  assert.ok(landscape.labels.find(({ value }) => value === 'Mixtapes').low > 0);
  const portrait = renderPlayer(base, { orientation: 'portrait', textSize: 'medium' });
  assert.deepEqual([portrait.width, portrait.height], [222, 480]);
  assert.equal(portrait.pixels[30 * 222 + 210], base.palette[4]);
  assert.equal(portrait.pixels[200 * 222 + 150], 65535);
  assert.equal(portrait.pixels[223 * 222], base.palette[18]);
  const text = renderPlayer(base, { screen: 'now_playing', mode: 'spectrum' });
  assert.ok(text.labels.find(({ value }) => value === 'Late Night Signals').low > 0);
  for (const mode of ['cover', 'cassette', 'vu', 'spectrum']) {
    const a = renderPlayer(base, { screen: 'now_playing', mode, contrast: false });
    assert.equal(a.pixels.length, 480 * 222);
  }
});

test('preview cover art uses the right-hand artwork crop and retains the missing-cover placeholder', async () => {
  const { renderPlayer } = await import(new URL('player-renderer.js', studio));
  const albumArt = asset('splash', 4, 2);
  albumArt.pixels.set([0, 0, 0xf800, 0x07e0, 0, 0, 0x001f, 0xffff]);
  albumArt.alpha.fill(15);
  const options = { screen: 'now_playing', mode: 'cover', albumArt };
  const frame = renderPlayer({ ...theme, assets: [] }, options);
  const pixel = (x, y) => frame.pixels[y * frame.width + x];
  assert.deepEqual([pixel(16, 42), pixel(127, 42), pixel(16, 153), pixel(127, 153)],
    [0xf800, 0x07e0, 0x001f, 0xffff]);
  const placeholder = renderPlayer({ ...theme, assets: [] }, { ...options, missingCover: true });
  assert.deepEqual(placeholder.pixels, renderPlayer({ ...theme, assets: [] }, { ...options, albumArt: undefined, missingCover: true }).pixels);
});

test('Studio selects native artwork and centers the unscaled power frames on each panel', async () => {
  const { renderPlayer, selectAsset } = await import(new URL('player-renderer.js', studio));
  const panels = [asset('home', 480, 222), asset('home', 320, 170), asset('home', 320, 240)];
  const power = asset('power_on_00', 160, 96, { orientation: 'any' });
  power.pixels.fill(0xf803);
  for (const panel of panels) {
    assert.equal(selectAsset(panels, 'home', 'landscape', 'medium', panel), panel);
    for (const orientation of ['portrait', 'landscape']) {
      const frame = renderPlayer({ ...theme, assets: [power] }, { display: panel, orientation, power: power.slot });
      const first = (frame.height - 96) / 2 * frame.width + (frame.width - 160) / 2;
      assert.equal(frame.pixels[first - 1], theme.palette[0]);
      assert.equal(frame.pixels[first], 0xf803);
      assert.equal(frame.pixels[first + 95 * frame.width + 159], 0xf803);
      assert.equal(frame.pixels[first + 96 * frame.width], theme.palette[0]);
    }
  }
});

test('Studio renders each device at its native size in both orientations', async () => {
  const { renderPlayer } = await import(new URL('player-renderer.js', studio));
  const configText = readFileSync(new URL('../site/players-config.js', import.meta.url), 'utf8');
  const config = JSON.parse(configText.slice(configText.indexOf(' = {') + 3).trim().slice(0, -1));
  for (const { id, screen } of config.players) {
    for (const orientation of ['landscape', 'portrait']) {
      const size = orientation === 'portrait' ? [screen.height, screen.width] : [screen.width, screen.height];
      for (const mode of ['cover', 'cassette', 'vu', 'spectrum']) {
        const frame = renderPlayer(theme, { orientation, display: screen, screen: 'now_playing', mode });
        assert.deepEqual([frame.width, frame.height], size, `${id} ${orientation} ${mode}`);
        assert.equal(frame.pixels.length, size[0] * size[1]);
      }
    }
  }
});

test('Cassette shows the backdrop through its shell with opaque labels and visible tape transfer', async () => {
  const { renderPlayer } = await import(new URL('player-renderer.js', studio));
  const { textRun } = await import(new URL('player-font.js', studio));
  const { blend565, rgb565 } = await import(new URL('art-codec.js', studio));
  const { ROLES } = await codec();
  assert.equal(textRun('Late Night Signals', { x: 0, y: 0, width: 90, height: 28 }, 22, true, 'left', true).text, 'Late N…');
  const art = asset('cassette_label', 160, 48, { orientation: 'any' });
  art.pixels.fill(0xffff);
  const backdrop = asset('now_playing', 480, 222);
  backdrop.pixels.fill(0xf800);
  const upright = asset('now_playing', 222, 480, { orientation: 'portrait' });
  upright.pixels.fill(0xf800);
  const base = { ...theme, assets: [art, backdrop, upright], style: [{ kind: 'now_playing', target: 'align', value: 1 }] };
  const color = (role) => base.palette[ROLES.indexOf(role)];
  const well = blend565(color('background'), color('header_background'), 10);
  const tapeEdge = rgb565(201, 145, 93);
  const tapeBody = rgb565(128, 78, 49);
  const flange = blend565(well, color('header_text'), 3);
  const paper = blend565(color('backdrop_top'), color('header_text'), 10);
  for (const orientation of ['landscape', 'portrait']) {
    for (const textSize of ['small', 'medium', 'large']) {
      const frame = renderPlayer(base, { screen: 'now_playing', mode: 'cassette', orientation, textSize,
        artist: 'The Night Drive Tour Ensemble' });
      const portrait = orientation === 'portrait';
      const [x, y] = portrait ? [31, 89] : [290, 17];
      const face = portrait ? blend565(color('header_background'), color('header_top'), 8)
        : blend565(color('background'), color('header_top'), 3);
      const behindFace = ((0xf800 & 0xe79c) >> 2) + face - ((face & 0xe79c) >> 2);
      const [shellX, shellY] = portrait ? [22, 108] : [19, 30];
      assert.equal(frame.pixels[shellY * frame.width + shellX], behindFace);
      assert.notEqual(behindFace, face);
      assert.equal(frame.labels.some(({ value }) => value === 'Now Playing'), portrait);
      if (!portrait) {
        const edge = frame.pixels[20 * frame.width + 6];
        assert.notEqual(edge, base.palette[0]);
        assert.equal(edge, frame.pixels[20 * frame.width + 473]);
        assert.equal(frame.pixels[29 * frame.width + 1], base.palette[0]);
        assert.equal(frame.pixels[30 * frame.width + 1], 0xf800);
      }
      for (let row = y; row < y + art.height; row++) {
        assert.ok(frame.pixels.subarray(row * frame.width + x, row * frame.width + x + art.width)
          .every((pixel) => pixel === 0xffff), `${orientation}, ${textSize}: label artwork is unobstructed`);
      }
      const [leftHub, rightHub, reelY] = portrait ? [70, 152, 170] : [138, 342, 120];
      const tapeY = reelY + 24;
      for (let row = tapeY - 1; row <= tapeY + 1; row++) {
        const start = row * frame.width + leftHub + 28;
        const end = row * frame.width + rightHub - 27;
        const tape = row === tapeY ? tapeEdge : tapeBody;
        assert.ok(frame.pixels.subarray(start, end).every((pixel) => pixel === tape),
          `${orientation}, ${textSize}: tape spans the bottom of the window`);
      }
      const center = (leftHub + rightHub) >> 1;
      assert.equal(frame.pixels[reelY * frame.width + center], well);
      assert.equal(frame.pixels[(reelY + 22) * frame.width + leftHub + 14], tapeEdge);
      assert.equal(frame.pixels[(reelY + 20) * frame.width + rightHub - 14], tapeEdge);
      const packY = (reelY - 18) * frame.width;
      const rimY = (reelY - 20) * frame.width;
      assert.equal(frame.pixels[packY + leftHub], tapeBody);
      assert.equal(frame.pixels[rimY + leftHub], tapeEdge);
      assert.equal(frame.pixels[packY + rightHub], flange);
      if (textSize === 'medium') {
        const options = { screen: 'now_playing', mode: 'cassette', orientation, textSize };
        for (const [progress, upper, middle] of [
          [.01, [tapeBody, flange], [tapeBody, flange]],
          [.5, [flange, flange], [tapeBody, tapeBody]],
          [.99, [flange, tapeBody], [flange, tapeBody]],
        ]) {
          const winding = renderPlayer(base, { ...options, progress });
          const sample = (offset) => [leftHub, rightHub].map((hub) =>
            winding.pixels[(reelY - offset) * frame.width + hub]);
          assert.deepEqual(sample(21), upper, `${orientation} at ${progress}: outer windings`);
          assert.deepEqual(sample(15), middle, `${orientation} at ${progress}: inner windings`);
        }
        const blank = renderPlayer({ ...base, assets: [backdrop, upright] }, options);
        assert.equal(blank.pixels[y * frame.width + x], paper);
        const transparent = { ...art, alpha: new Uint8Array(art.alpha.length) };
        const themed = renderPlayer({ ...base, assets: [transparent, backdrop, upright] }, options);
        assert.equal(themed.pixels[y * frame.width + x], color('backdrop_top'));
      }
      const names = ['Late Night Signals', 'The Night Drive Tour Ensemble', 'After Hours'];
      const format = 'FLAC · 96 kHz · 24 bit';
      assert.equal(frame.labels.some(({ value }) => value === format), portrait);
      for (const value of portrait ? [...names, format] : names) {
        const label = frame.labels.find((entry) => entry.value === value);
        assert.ok(label, `${orientation}, ${textSize}: ${value} is visible`);
        assert.equal(label.x, portrait ? 12 : 26);
        assert.ok(label.x + label.width <= x || label.y >= y + art.height,
          `${orientation}, ${textSize}: ${value} is clear of the artwork`);
        if (!portrait) assert.ok(label.y + label.height <= 90);
      }
    }
  }
});

test('16-bit grayscale PNG decoding preserves full mid-tone range without clipping to white', async () => {
  const { decodePng } = await import(new URL('png.js', studio));
  const { crc32 } = await codec();
  const { rgb565 } = await import(new URL('art-codec.js', studio));

  const sig = Uint8Array.of(137, 80, 78, 71, 13, 10, 26, 10);
  const chunk = (name, content) => {
    const out = new Uint8Array(12 + content.length);
    const view = new DataView(out.buffer);
    view.setUint32(0, content.length);
    out.set(new TextEncoder().encode(name), 4);
    out.set(content, 8);
    view.setUint32(out.length - 4, crc32(out.subarray(4, out.length - 4)));
    return out;
  };
  const ihdr = new Uint8Array(13);
  const ihdrView = new DataView(ihdr.buffer);
  ihdrView.setUint32(0, 4);
  ihdrView.setUint32(4, 1);
  ihdr.set([16, 0, 0, 0, 0], 8); // 16-bit grayscale (color type 0, depth 16)
  // Filter byte 0 followed by 4 big-endian uint16 samples: 0x0000, 0x4000, 0x8000, 0xffff
  const raw = Uint8Array.of(0, 0x00, 0x00, 0x40, 0x00, 0x80, 0x00, 0xff, 0xff);
  const compressed = new Uint8Array(
    await new Response(new Blob([raw]).stream().pipeThrough(new CompressionStream('deflate'))).arrayBuffer(),
  );
  const blob = new Blob([sig, chunk('IHDR', ihdr), chunk('IDAT', compressed), chunk('IEND', new Uint8Array())], { type: 'image/png' });
  const decoded = await decodePng(blob, (w, h) => w === 4 && h === 1, true);
  assert.deepEqual([...decoded.pixels], [
    rgb565(0, 0, 0),
    rgb565(64, 64, 64),
    rgb565(128, 128, 128),
    rgb565(255, 255, 255),
  ]);
  assert.deepEqual([...decoded.alpha], [15, 15, 15, 15]);
});

test('v2 fullscreen cassette packs encode, validate in Python, and decode without breaking compact links', async () => {
  const { encodeTheme, decodeTheme, CASSETTE_SLOTS } = await codec();
  const { encodeThemeLink, decodeThemeLink } = await import(new URL('theme-link.js', studio));
  const cassetteAssets = [
    asset('cassette_shell', 480, 222, { orientation: 'landscape', text_size: 'any', codec: 'indexed' }),
    ...CASSETTE_SLOTS.slice(1).map((slot) => asset(slot, 124, 124, { orientation: 'landscape', text_size: 'any', codec: 'indexed' })),
  ];
  const cassetteTheme = {
    ...theme,
    style: [{ kind: 'now_playing', target: 'fullscreen_cassette', value: 1 }],
    assets: cassetteAssets,
  };
  const packed = encodeTheme(cassetteTheme);
  const dir = temporaryDirectory();
  try {
    const path = join(dir, 'fullscreen-cassette.gtheme');
    writeFileSync(path, packed.bytes);
    const info = JSON.parse(execFileSync(python, [validator, '--check', path]));
    assert.equal(info.assets.length, 25);
  } finally {
    rmSync(dir, { recursive: true });
  }
  const decoded = decodeTheme(packed.bytes);
  assert.deepEqual(decoded.style, [{ kind: 'now_playing', target: 'fullscreen_cassette', value: 1 }]);
  assert.equal(decoded.assets.length, 25);
  assert.equal(decoded.assets[0].slot, 'cassette_shell');
  assert.equal(decoded.assets[1].slot, 'cassette_reel_0_00');
  assert.equal(decoded.assets[24].slot, 'cassette_reel_1_11');
  assert.deepEqual(encodeTheme(decoded).bytes, packed.bytes);

  // Compact 60-character theme links stay backwards-compatible even if fullscreen_cassette is present.
  const link = encodeThemeLink(decoded);
  assert.match(link, /^[A-Za-z0-9_-]{60}$/);
  assert.deepEqual(decodeThemeLink(link), {
    palette: theme.palette, base: theme.base, horizon: true, header_rule: false, style: [],
  });

  // Incomplete cassette sets or missing style are rejected consistently with theme_pack.py.
  assert.throws(() => encodeTheme({ ...cassetteTheme, style: [] }), /fullscreen_cassette/);
  assert.throws(() => encodeTheme({ ...cassetteTheme, assets: cassetteAssets.slice(0, 2) }), /complete reel sequence/);
});

test('Cassette mode scales safely on compact ECHO MINI and DAP Neo screens without overflow', async () => {
  const { renderPlayer } = await import(new URL('player-renderer.js', studio));
  const art = asset('cassette_label', 160, 48, { orientation: 'any' });
  art.pixels.fill(0xffff);
  const base = { ...theme, assets: [art] };
  for (const display of [{ width: 320, height: 170 }, { width: 320, height: 240 }]) {
    for (const orientation of ['landscape', 'portrait']) {
      for (const textSize of ['small', 'medium', 'large']) {
        const frame = renderPlayer(base, { screen: 'now_playing', mode: 'cassette', orientation, textSize, display });
        const expectedW = orientation === 'portrait' ? display.height : display.width;
        const expectedH = orientation === 'portrait' ? display.width : display.height;
        assert.deepEqual([frame.width, frame.height], [expectedW, expectedH]);
        assert.equal(frame.pixels.length, expectedW * expectedH);
        for (const label of frame.labels) {
          assert.ok(label.x >= 0 && label.x + label.width <= frame.width, `${display.width}x${display.height} ${orientation} ${label.value}`);
          assert.ok(label.y >= 0 && label.y + label.height <= frame.height, `${display.width}x${display.height} ${orientation} ${label.value}`);
        }
        // In compact landscape, metadata labels stay clear of the cassette label artwork on the right.
        if (orientation === 'landscape') {
          const title = frame.labels.find(({ value }) => value === 'Late Night Signals');
          assert.ok(title, `${display.width}x${display.height}: title present`);
          assert.ok(title.x + title.width < 194, `${display.width}x${display.height}: title clear of right label`);
        }
      }
    }
  }
});

test('Portrait Now Playing metadata stays above the progress bar on 170×320 and 240×320 screens', async () => {
  const { renderPlayer } = await import(new URL('player-renderer.js', studio));
  const metadata = ['Late Night Signals', 'The Night Drive Tour Ensemble', 'After Hours', 'FLAC · 96 kHz · 24 bit'];
  for (const display of [{ width: 320, height: 170 }, { width: 320, height: 240 }]) {
    for (const mode of ['cassette', 'cover', 'vu', 'spectrum']) {
      for (const textSize of ['small', 'medium', 'large']) {
        const where = `${display.height}x${display.width} ${mode} ${textSize}`;
        const frame = renderPlayer(theme, { screen: 'now_playing', orientation: 'portrait', mode, textSize, display,
          artist: metadata[1] });
        assert.deepEqual([frame.width, frame.height], [display.height, display.width], where);
        const barY = frame.height - 78;
        const timeY = frame.height - 70;
        assert.equal(barY, 242, where);
        const drawn = frame.labels.filter(({ value }) => metadata.includes(value));
        for (const value of metadata.slice(0, 2)) {
          assert.ok(drawn.some((label) => label.value === value), `${where}: ${value} is visible`);
        }
        for (const label of drawn) {
          assert.ok(label.y + label.height <= barY - 2, `${where}: ${label.value} clears the progress bar`);
          assert.ok(label.y + label.height <= timeY, `${where}: ${label.value} clears the timestamps`);
          assert.ok(label.x >= 0 && label.x + label.width <= frame.width, `${where}: ${label.value} fits the width`);
        }
        for (const [index, label] of drawn.entries()) {
          for (const other of drawn.slice(index + 1)) {
            assert.ok(label.y + label.height <= other.y || other.y + other.height <= label.y,
              `${where}: ${label.value} and ${other.value} do not overlap`);
          }
        }
      }
    }
  }
});

class StudioElement extends EventTarget {
  constructor(tag = 'div') {
    super();
    Object.assign(this, { tagName: tag.toUpperCase(), children: [], dataset: {}, attributes: new Map(),
      value: '', hidden: false, checked: false, disabled: false, writes: 0, text: '',
      style: { setProperty() {} }, classList: { add() {}, remove() {} } });
  }
  set id(value) { this.name = value; StudioElement.page.set(value, this); }
  get id() { return this.name ?? ''; }
  set textContent(value) { this.text = String(value); this.writes++; }
  get textContent() { return this.text; }
  append(...nodes) { this.children.push(...nodes); }
  prepend(...nodes) { this.children.unshift(...nodes); }
  replaceChildren(...nodes) {
    this.children = nodes;
    const chosen = nodes.find(({ selected }) => selected);
    if (chosen) this.value = chosen.value;
  }
  setAttribute(name, value) { this.attributes.set(name, value); }
  getAttribute(name) { return this.attributes.get(name) ?? null; }
  querySelector() { return this.children[0] ?? (this.inner ??= new StudioElement()); }
  getContext() { return new Proxy({}, { get: () => () => undefined, set: () => true }); }
  click() { this.dispatchEvent(new Event('click')); }
  focus() {}
}

const wait = globalThis.setTimeout;
let studioRuns = 0;
async function openStudio(address, { files = new Map() } = {}) {
  const brand = identity.name;
  const page = new Map();
  StudioElement.page = page;
  const timers = [];
  const window = new EventTarget();
  const document = Object.assign(new EventTarget(), {
    hidden: false,
    createElement: (tag) => new StudioElement(tag),
    querySelectorAll: () => [],
    getElementById(id) {
      if (!page.has(id)) new StudioElement().id = id;
      return page.get(id);
    },
  });
  await import('../site/players-config.js');
  const stubs = {
    window, document, location: new URL(address), matchMedia: () => new EventTarget(),
    setTimeout: (done, ms) => { const timer = wait(done, ms); timers.push(timer); return timer; },
    requestAnimationFrame: () => 1, history: { replaceState() {} },
    Option: class { constructor(text, value, initial, selected) { Object.assign(this, { text, value, selected }); } },
    fetch: async (url) => {
      const path = String(url).replace(galleryRaw.href, '');
      if (path.startsWith('file:')) return new Response(readFileSync(new URL(url)));
      const body = files.get(path) ?? readFileSync(new URL('../' + path, import.meta.url));
      return new Response(body);
    },
  };
  const kept = Object.keys(stubs).map((name) => [name, Object.getOwnPropertyDescriptor(globalThis, name)]);
  for (const [name, value] of Object.entries(stubs)) {
    Object.defineProperty(globalThis, name, { value, configurable: true, writable: true });
  }
  assert.ok(globalThis[brand.toUpperCase() + '_PLAYERS_CONFIG']);
  await import(new URL('studio.js?run=' + studioRuns++, studio));
  const field = (id) => document.getElementById(id);
  return {
    field, window,
    edit(id, value, finish = true) {
      field(id).value = value;
      field(id).dispatchEvent(new Event('input'));
      if (finish) field(id).dispatchEvent(new Event('change'));
    },
    visit(hash) {
      globalThis.location.hash = hash;
      window.dispatchEvent(new Event('hashchange'));
    },
    async until(ready) {
      for (let tries = 0; tries < 200 && !ready(); tries++) await new Promise((done) => setTimeout(done, 10));
      assert.ok(ready(), field('studio-status').textContent);
    },
    leaving() {
      const event = new Event('beforeunload', { cancelable: true });
      window.dispatchEvent(event);
      return event.defaultPrevented;
    },
    close() {
      timers.forEach(clearTimeout);
      for (const [name, held] of kept) {
        if (held) Object.defineProperty(globalThis, name, held);
        else delete globalThis[name];
      }
    },
  };
}

const pause = (ms) => new Promise((done) => setTimeout(done, ms));

test('The skip link keeps edits to a theme opened from the gallery', async () => {
  const page = await openStudio(`https://example.org/studio.html?theme=${galleryListing.id}`);
  try {
    await page.until(() => page.field('current-theme').textContent === galleryListing.name);
    page.edit('meta-name', 'My remix');
    page.visit('#main');
    await pause(100);
    assert.equal(page.field('current-theme').textContent, 'My remix');
    const { encodeThemeLink } = await import(new URL('theme-link.js', studio));
    const { builtinPalette } = await import(new URL('palette.js', studio));
    page.visit('#p=' + encodeThemeLink(builtinPalette('classic')));
    await pause(20);
    assert.equal(page.field('current-theme').textContent, 'Shared theme');
  } finally { page.close(); }
});

test('Typing a name encodes the pack once, after a pause', async () => {
  const page = await openStudio('https://example.org/studio.html');
  try {
    const size = page.field('pack-size');
    const before = size.writes;
    for (const name of ['M', 'Mi', 'Mix']) page.edit('meta-name', name, false);
    assert.equal(size.writes, before);
    assert.equal(page.field('current-theme').textContent, 'Mix');
    await pause(500);
    assert.equal(size.writes, before + 1);
    page.edit('meta-name', 'Mixtape', false);
    page.field('meta-name').dispatchEvent(new Event('change'));
    assert.equal(size.writes, before + 2);
    await pause(500);
    assert.equal(size.writes, before + 2);
  } finally { page.close(); }
});

test('A download straight after typing holds the new name', async () => {
  const page = await openStudio('https://example.org/studio.html');
  const saved = [];
  const { createObjectURL } = URL;
  try {
    URL.createObjectURL = (blob) => { saved.push(blob); return createObjectURL.call(URL, blob); };
    page.edit('meta-name', 'Typed just now', false);
    page.field('download-pack').click();
    await page.until(() => saved.length === 1);
    const { decodeTheme } = await codec();
    assert.equal(decodeTheme(await saved[0].arrayBuffer()).name, 'Typed just now');
  } finally {
    URL.createObjectURL = createObjectURL;
    page.close();
  }
});

test('Leaving asks first only while the theme has unsaved edits', async () => {
  const page = await openStudio(`https://example.org/studio.html?theme=${galleryListing.id}`);
  try {
    await page.until(() => page.field('current-theme').textContent === galleryListing.name);
    assert.equal(page.leaving(), false);
    page.edit('meta-name', 'Half typed', false);
    assert.equal(page.leaving(), true);
    page.edit('meta-name', 'Renamed');
    assert.equal(page.leaving(), true);
    page.field('undo').click();
    assert.equal(page.leaving(), false);
    page.field('redo').click();
    assert.equal(page.leaving(), true);
    page.field('download-pack').click();
    await page.until(() => !page.leaving());
  } finally { page.close(); }
});

function fakeAudio({ seconds, decoded = 2 }) {
  const calls = { decodes: 0, states: [] };
  const node = () => ({ connect() {}, disconnect() {}, gain: {}, start() {}, stop() {} });
  class Context {
    constructor() { this.state = 'suspended'; this.currentTime = 0; calls.context = this; }
    async resume() { this.state = 'running'; calls.states.push('running'); }
    async suspend() { this.state = 'suspended'; calls.states.push('suspended'); }
    createGain() { return node(); }
    createAnalyser() { return node(); }
    createChannelSplitter() { return node(); }
    createBufferSource() { return (calls.source = node()); }
    createBuffer(channels, length, rate) {
      return { duration: length / rate, getChannelData: () => new Float32Array(16) };
    }
    async decodeAudioData() {
      calls.decodes++;
      if (decoded === null) throw new Error('Unknown audio format.');
      return { duration: decoded };
    }
  }
  class Media extends EventTarget {
    set src(value) {
      this.duration = seconds;
      queueMicrotask(() => this.dispatchEvent(new Event(seconds === undefined ? 'error' : 'loadedmetadata')));
    }
    removeAttribute() {}
    load() {}
  }
  globalThis.AudioContext = Context;
  globalThis.Audio = Media;
  return calls;
}

const audioFile = () => Object.assign(new Blob([new Uint8Array(64)]), { name: 'mix.mp3' });
const sized = (bytes) => new Proxy(audioFile(), { get: (blob, name) => {
  if (name === 'size') return bytes;
  const value = blob[name];
  return typeof value === 'function' ? value.bind(blob) : value;
} });

test('The audio engine rests while nothing plays', async () => {
  const { StudioAudio } = await import(new URL('audio.js', studio));
  const calls = fakeAudio({ seconds: 2 });
  const audio = new StudioAudio();
  await audio.playFile(audioFile(), () => true);
  assert.equal(calls.context.state, 'running');
  audio.pause();
  assert.equal(calls.context.state, 'suspended');
  audio.resume();
  assert.equal(calls.context.state, 'running');
  let ended = 0;
  audio.onend = () => { ended++; };
  calls.source.onended();
  assert.equal(ended, 1);
  assert.equal(calls.context.state, 'suspended');

  const broken = fakeAudio({ seconds: 2, decoded: null });
  await assert.rejects(new StudioAudio().playFile(audioFile(), () => true), /Unknown audio/);
  assert.equal(broken.context.state, 'suspended');

  const late = fakeAudio({ seconds: 2 });
  await new StudioAudio().playFile(audioFile(), () => false);
  assert.equal(late.context.state, 'suspended');
});

test('A recording too long to decode in memory is refused before decoding', async () => {
  const { StudioAudio } = await import(new URL('audio.js', studio));
  const long = fakeAudio({ seconds: 3 * 3600 });
  await assert.rejects(new StudioAudio().playFile(audioFile(), () => true), /20 minutes/);
  assert.equal(long.decodes, 0);
  assert.equal(long.context.state, 'suspended');

  const unknown = fakeAudio({ seconds: undefined });
  await assert.rejects(new StudioAudio().playFile(sized(100 * 1024 * 1024), () => true), /20 minutes/);
  assert.equal(unknown.decodes, 0);
  await new StudioAudio().playFile(sized(4 * 1024 * 1024), () => true);
  assert.equal(unknown.decodes, 1);

  const album = fakeAudio({ seconds: 19 * 60 });
  await new StudioAudio().playFile(sized(100 * 1024 * 1024), () => true);
  assert.equal(album.decodes, 1);
});

test('each built-in palette is selectable in the Theme Studio preset menu', async () => {
  const page = await openStudio('https://example.org/studio.html');
  try {
    const { BASES } = await import(new URL('gtheme-codec.js', studio));
    const choices = page.field('preset').children;
    for (const base of BASES) {
      const option = choices.find(entry => entry.value === base);
      assert.ok(option, base);
      page.edit('preset', base);
      await page.until(() => page.field('current-theme').textContent === option.text);
    }
  } finally { page.close(); }
});

test('the five firmware palettes match Theme Studio after RGB565 conversion', async () => {
  const { BUILTINS } = await import(new URL('builtins.js', studio));
  const { BASES, ROLES } = await import(new URL('gtheme-codec.js', studio));
  const { builtinPalette } = await import(new URL('palette.js', studio));
  const { rgb565 } = await import(new URL('art-codec.js', studio));
  const source = readFileSync(join(root, 'firmware/src/app/default_theme.c'), 'utf8');
  const blocks = source.split('.colors = {').slice(1);
  assert.deepEqual(Object.keys(BUILTINS), BASES);
  assert.equal(blocks.length, BASES.length);
  for (const [index, base] of BASES.entries()) {
    const colors = Object.fromEntries(Array.from(blocks[index].matchAll(
      /\.(\w+) = COLOR_RGB\((\d+), (\d+), (\d+)\)/g
    ), ([, role, r, g, b]) => [role, rgb565(+r, +g, +b)]));
    const theme = builtinPalette(base);
    assert.deepEqual(Array.from(theme.palette), ROLES.map(role => colors[role]), base);
    for (const flag of ['horizon', 'header_rule']) {
      assert.ok(blocks[index].includes('.' + flag + ' = ' + theme[flag]), base + ' ' + flag);
    }
  }
});

test('built-in themes keep labels and controls legible on native displays', async () => {
  const { BASES, ROLES } = await import(new URL('gtheme-codec.js', studio));
  const { builtinPalette } = await import(new URL('palette.js', studio));
  const { rgb888 } = await import(new URL('art-codec.js', studio));
  const { interpolate } = await import(new URL('player-renderer.js', studio));
  const light = color => rgb888(color).map(n => n / 255)
    .map(c => c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4)
    .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0.05);
  const failures = [];
  for (const base of BASES) {
    const { palette } = builtinPalette(base);
    const p = Object.fromEntries(ROLES.map((role, i) => [role, palette[i]]));
    p.focus = interpolate(p.selection_background, p.selection_top, 1, 10);
    function check(bg, inks, minimum = 4.5) {
      for (const ink of inks.split(' ')) {
        const value = light(p[ink]) / light(p[bg]);
        const ratio = Math.max(value, 1 / value);
        if (ratio < minimum) failures.push([base, ink, bg, ratio.toFixed(2)]);
      }
    }
    check('background', 'text text_secondary text_tertiary accent accent_alt success danger');
    check('header_background', 'header_text');
    check('focus', 'selection_text text_secondary accent danger');
    check('background', 'scrollbar_thumb chevron', 3);
    check('focus', 'chevron', 3);
    check('backdrop_bottom', 'text accent');
  }
  assert.deepEqual(failures, []);
});
