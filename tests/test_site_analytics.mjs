import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { readdirSync, readFileSync } from 'node:fs';
import { test } from 'node:test';
import { runInNewContext } from 'node:vm';

const source = readFileSync(new URL('../site/analytics.js', import.meta.url), 'utf8');
const identity = JSON.parse(readFileSync(new URL('../firmware/identity.json', import.meta.url), 'utf8'));
const brand = identity.name.toLowerCase();
const maker = identity.manufacturer.toLowerCase();
const domain = `${brand}.com`;
const site = `https://${domain}`;
const repository = `https://github.com/0x${maker}/${brand}`;
const languageBuilderEvent = `${brand}:language-builder`;
const studioEvent = `${brand}:studio`;
const docsTitle = `${identity.name} Docs`;
const websiteId = '7776169d-25f5-4420-bed8-810b4fbacdc7';
const pages = ['index', 'firmware', 'docs', 'hardware', 'companion', 'install', 'build', 'recovery', 'languages', 'fonts', 'themes', 'comparison', 'studio', 'brand', 'players', 'changelog'];
const paths = ['/', ...pages.map((page) => `/${page}.html`)];

function visit(overrides = {}) {
  const calls = [];
  const listeners = new Map();
  const environment = {
    location: new URL(`${site}/docs.html?token=private#secret`),
    navigator: { language: 'en-US' },
    window: {},
    localStorage: { getItem: () => null },
    document: {
      title: docsTitle,
      currentScript: { dataset: { domain, websiteId, paths: [...paths, '/choose-a-player.html', '/vs-podium.html'].join(',') } },
      referrer: 'https://search.example/results?q=private#secret',
    },
    URL, URLSearchParams, AbortSignal: { timeout: (ms) => ms },
    fetch: (url, options) => {
      calls.push({ url, ...options, body: JSON.parse(options.body) });
      return Promise.resolve();
    },
    ...overrides,
  };
  environment.document.addEventListener = (name, handler) => listeners.set(name, handler);
  runInNewContext(source, environment);
  return { calls, environment, emit: (type, event) => listeners.get(type)?.(event) };
}

function link(href, attributes = {}, selectors = []) {
  const anchor = {
    href: new URL(href, site).href,
    dataset: {},
    ...attributes,
    closest: (selector) => selectors.includes(selector) ? anchor : null,
  };
  return anchor;
}

function click(visit, target) {
  const event = { target, button: 0, preventDefault: () => assert.fail('analytics prevented a click') };
  visit.emit('click', event);
}

function clickLink(visit, anchor) {
  click(visit, { closest: (selector) => selector === 'a[href]' ? anchor : null });
}

function expectEvents({ calls }, events, path = '/docs.html') {
  assert.deepEqual(calls.map(({ body }) => body), [undefined, ...events].map((event) => ({
    type: 'event',
    payload: {
      website: websiteId, hostname: domain, url: path, title: docsTitle, language: 'en-US',
      referrer: 'https://search.example/',
      ...(event && { name: event[0], data: event[1] }),
    },
  })));
  for (const call of calls) {
    assert.equal(call.url, `https://umami.apps.${maker}.com/api/send`);
    assert.equal(call.method, 'POST');
    assert.equal(call.headers['Content-Type'], 'application/json');
    assert.equal(call.credentials, 'omit');
    assert.equal(call.referrerPolicy, 'no-referrer');
    assert.equal(call.keepalive, true);
    assert.equal(call.signal, 1500);
  }
}

test('each public page loads one deferred tracker with the same website and route scope', () => {
  for (const page of pages) {
    const html = readFileSync(new URL(`../site/${page}.html`, import.meta.url), 'utf8');
    const tags = html.match(/<script\b[^>]*\bsrc="analytics\.js"[^>]*><\/script>/g) ?? [];
    assert.equal(tags.length, 1, page);
    assert.match(tags[0], /\bdefer\b/);
    assert.ok(tags[0].includes(`data-website-id="${websiteId}"`));
    assert.ok(tags[0].includes(`data-domain="${domain}"`));
    assert.ok(tags[0].includes(`data-paths="${paths.join(',')}"`));
  }
});

test('a production navigation sends one pageview without URL details or credentials', () => {
  const { calls } = visit();
  assert.equal(calls.length, 1);
  assert.equal(calls[0].url, `https://umami.apps.${maker}.com/api/send`);
  assert.equal(calls[0].body.type, 'event');
  assert.equal(calls[0].body.payload.website, websiteId);
  assert.equal(calls[0].body.payload.url, '/docs.html');
  assert.equal(calls[0].body.payload.title, docsTitle);
  assert.equal(calls[0].body.payload.referrer, 'https://search.example/');
  assert.equal(calls[0].credentials, 'omit');
  assert.equal(calls[0].referrerPolicy, 'no-referrer');
  assert.doesNotMatch(JSON.stringify(calls), /private|secret|token/);
  expectEvents({ calls }, []);
  for (const pathname of paths) {
    assert.equal(visit({ location: new URL(`${site}${pathname}`) }).calls.length, 1);
  }
});

test('heatmaps load only after a clean production homepage obtains an Umami session', async () => {
  const record = async (url, overrides = {}) => {
    const scripts = [];
    const context = {};
    context.top = context;
    const session = visit({
      location: new URL(url),
      window: context,
      fetch: async () => ({ ok: true, json: async () => ({ cache: 'test-cache' }) }),
      ...overrides,
    });
    Object.assign(session.environment.document, {
      head: { append: (script) => scripts.push(script) },
      createElement: () => ({ dataset: {} }),
    });
    await new Promise((done) => setImmediate(done));
    return { scripts, context };
  };
  const active = await record(site + '/');
  assert.equal(active.scripts.length, 1);
  assert.equal(active.scripts[0].src, `https://umami.apps.${maker}.com/recorder.js`);
  assert.equal(active.scripts[0].dataset.websiteId, websiteId);
  assert.equal(active.scripts[0].referrerPolicy, 'no-referrer');
  assert.equal(active.context.umami.getSession().cache, 'test-cache');
  for (const suffix of ['/docs.html', '/es/', '/?private=1', '/#private']) {
    assert.equal((await record(site + suffix)).scripts.length, 0);
  }
  for (const overrides of [
    { navigator: { doNotTrack: '1' } },
    { navigator: { globalPrivacyControl: true } },
    { localStorage: { getItem: () => '1' } },
    { window: { top: {} } },
    { fetch: async () => ({ ok: true, json: async () => ({}) }) },
  ]) {
    assert.equal((await record(site + '/', overrides)).scripts.length, 0);
  }
});

test('validation hosts, local files, health probes, and unknown pages do not collect', () => {
  assert.equal(visit({ window: { name: 'umami.disabled' } }).calls.length, 0);
  for (const url of [
    `https://${brand}.apps.${maker}.com/`, `http://${domain}/`,
    'http://localhost/', 'file:///site/index.html', `${site}/healthz`,
    `${site}/not-a-page`, `${site}/assets/screens/home.png`,
  ]) {
    const session = visit({ location: new URL(url) });
    clickLink(session, link(repository));
    assert.equal(session.calls.length, 0, url);
  }
});

test('localized homepages collect only when explicitly listed as public routes', () => {
  const localized = ['es', 'de', 'ja', 'fr', 'pt', 'zh'].flatMap((code) => [`/${code}/`, `/${code}/index.html`]);
  const document = {
    title: identity.name, referrer: '',
    currentScript: { dataset: { domain, websiteId, paths: [...paths, ...localized].join(',') } },
  };
  for (const pathname of localized) {
    const { calls } = visit({ document, location: new URL(`${site}${pathname}?private=1#secret`) });
    assert.equal(calls.length, 1, pathname);
    assert.equal(calls[0].body.payload.url, pathname);
    assert.doesNotMatch(JSON.stringify(calls), /private|secret/);
  }
  for (const pathname of ['/ru/', '/es/docs.html', '/i18n/es.json']) {
    assert.equal(visit({ document, location: new URL(`${site}${pathname}`) }).calls.length, 0, pathname);
  }
});

test('privacy preferences and unavailable local storage suppress collection', () => {
  for (const overrides of [
    { navigator: { doNotTrack: '1' } }, { navigator: { doNotTrack: 'yes' } },
    { navigator: { globalPrivacyControl: true } },
    { localStorage: { getItem: () => '1' } },
    { localStorage: { getItem: () => { throw Error('denied'); } } },
    { localStorage: new Proxy({}, { get() { throw Error('denied'); } }) },
  ]) {
    const session = visit({ location: new URL(site + '/languages.html'), ...overrides });
    clickLink(session, link(repository));
    session.emit(languageBuilderEvent, { detail: { action: 'download-pack', code: 'es' } });
    assert.equal(session.calls.length, 0);
  }
});

test('changing a privacy preference applies to subsequent interactions', () => {
  let disabled = null;
  const session = visit({
    location: new URL(site + '/comparison.html'),
    localStorage: { getItem: (key) => key === 'umami.disabled' ? disabled : null },
  });
  disabled = '1';
  const target = { tagName: 'SELECT', id: 'comparison-players', value: 'echo' };
  session.emit('change', { target });
  clickLink(session, link(repository));
  expectEvents(session, [], '/comparison.html');
});

test('a failed collector does not interrupt the page', async () => {
  for (const fail of [
    () => { throw Error('offline'); },
    () => Promise.reject(Error('offline')),
  ]) {
    let attempts = 0;
    const session = visit({ fetch: () => { attempts++; return fail(); } });
    assert.doesNotThrow(() => clickLink(session, link(repository)));
    assert.equal(attempts, 2);
  }
  await new Promise((resolve) => setImmediate(resolve));
});

test('music font downloads identify the public file and release', () => {
  const session = visit({ location: new URL(site + '/fonts.html') });
  const assets = [`${brand.toUpperCase()}.FNT`, `${brand.toUpperCase()}.FNT.xz`, 'cjk.tbl'];
  for (const asset of assets) {
    clickLink(session, link(`${repository}/releases/download/fonts-v1/${asset}?private=1`));
  }
  expectEvents(session, assets.map((asset) => ['download', {
    kind: 'music-font', asset, platform: 'all', version: 'fonts-v1', placement: 'fonts',
  }]), '/fonts.html');
});

test('release and direct download clicks send one event with artifact metadata', () => {
  const session = visit();
  const releases = `${repository}/releases/download/`;
  const firmwareTag = 'v1.0.0-beta.1';
  const desktopTag = 'desktop-v1.0.0-beta.1';
  const downloads = [
    [desktopTag, `${brand}-desktop-macos-arm64.dmg`, 'companion', 'macos-arm64'],
    [desktopTag, `${brand}-desktop-macos-arm64.zip`, 'companion', 'macos-arm64'],
    [desktopTag, `${brand}-desktop-windows-x64.exe`, 'companion', 'windows-x64'],
    [desktopTag, `${brand}-desktop-linux-x86_64.AppImage`, 'companion', 'linux-x86_64'],
    [firmwareTag, 'ECHOECHO.img', 'firmware', 'echo'],
    ['direct', identity.update_file, 'firmware', 'echo'],
    [firmwareTag, 'vice-86.gtheme', 'theme', 'all'],
    ['direct', 'es.pack', 'language-pack', 'all'],
    [firmwareTag, 'SHA256SUMS', 'checksum', 'all'],
    [firmwareTag, `${brand}-source.tar.gz`, 'source', 'all'],
    [firmwareTag, 'firmware.json', 'other', 'all'],
    ['direct', 'examples.zip', 'other', 'all'],
  ];
  for (const [version, asset] of downloads) {
    const url = version === 'direct' ? '/files/' : releases + version + '/';
    clickLink(session, link(url + asset + '?lookup=private#secret'));
  }
  clickLink(session, link(`${repository}/archive/refs/tags/v1.2.3.zip`));
  clickLink(session, link('/files/es.pack', {}, ['header']));
  expectEvents(session, [
    ...downloads.map(([version, asset, kind, platform]) => ['download', { kind, asset, platform, version, placement: 'other' }]),
    ['download', { kind: 'source', asset: 'v1.2.3.zip', platform: 'all', version: 'v1.2.3', placement: 'other' }],
    ['download', { kind: 'language-pack', asset: 'es.pack', platform: 'all', version: 'direct', placement: 'header' }],
  ]);
});

test('retailer clicks distinguish the listing, retailer, product, and placement without sending URLs', () => {
  const cases = [
    ['/players.html', 'https://www.amazon.com/dp/B0GK61Y1FD', ['[data-player-card]'], 'amazon', 'player-card', 'echo', 'amazon-echo'],
    ['/', 'https://www.amazon.com/dp/B0GK61Y1FD', ['.home-hardware'], 'amazon', 'home-player', 'echo', 'amazon-echo'],
    ['/comparison.html', 'https://www.amazon.com/dp/B0GK61Y1FD', ['#player-price-row'], 'amazon', 'comparison-matrix', 'echo', 'amazon-echo'],
    ['/comparison.html', 'https://www.amazon.com/dp/B0GK61Y1FD', ['#hardware-prices'], 'amazon', 'price-list', 'echo', 'amazon-echo'],
    ['/choose-a-player.html', 'https://www.amazon.com/dp/B0GK61Y1FD', ['.buying-guide'], 'amazon', 'buying-guide', 'echo', 'amazon-echo'],
    ['/vs-podium.html', 'https://www.amazon.com/dp/B0GK61Y1FD', ['.switch-guide'], 'amazon', 'firmware-guide', 'echo', 'amazon-echo'],
    ['/install.html', 'https://www.amazon.com/dp/B0GK61Y1FD', ['#get-player'], 'amazon', 'install-hardware', 'echo', 'amazon-echo'],
    ['/', 'https://www.amazon.com/Snowsky-Echo/dp/B0GK61Y1FD/', ['.hero'], 'amazon', 'hero', 'echo', 'amazon-echo'],
    ['/hardware.html', 'https://s.click.aliexpress.com/e/_c3l6aw9p', [], 'aliexpress', 'hardware', 'echo', 'stone-digital-store'],
    ['/hardware.html', 'https://s.click.aliexpress.com/e/_c3VNY3EX', [], 'aliexpress', 'hardware', 'echo', 'stars-3c-store'],
    ['/install.html', 'https://www.aliexpress.us/item/echo-mini', [], 'aliexpress', 'install', 'echo-mini'],
    ['/comparison.html', 'https://www.amazon.com/dp/B0FCRML8L5', [], 'amazon', 'comparison', 'echo-mini', 'amazon-echo-mini'],
    ['/comparison.html', 'https://www.amazon.com/dp/B0DKTBW4NQ', [], 'amazon', 'comparison', 'hiby-r1', 'amazon-hiby-r1'],
    ['/comparison.html', 'https://www.amazon.com/dp/B0H2P1MFF5', [], 'amazon', 'comparison', 'echo-nano', 'amazon-echo-nano'],
    ['/comparison.html', 'https://www.amazon.com/dp/B0H6P5HWQC', [], 'amazon', 'comparison', 'hidizs-ap30', 'amazon-hidizs-ap30'],
    ['/comparison.html', 'https://www.amazon.com/dp/B0HCC3HNGX', [], 'amazon', 'comparison', 'shanling-q2', 'amazon-shanling-q2'],
    ['/comparison.html', 'https://www.amazon.com/dp/B0HHD6NKCF', [], 'amazon', 'comparison', 'fosi-dap-neo', 'amazon-fosi-dap-neo'],
    ['/comparison.html', 'https://www.amazon.com/dp/B0GHNTDBR9', [], 'amazon', 'comparison', 'snowsky-disc', 'amazon-snowsky-disc'],
    ['/comparison.html', 'https://www.amazon.com/dp/B0GX9H3CPJ', [], 'amazon', 'comparison', 'innioasis-y1', 'amazon-innioasis-y1'],
    ['/comparison.html', 'https://www.amazon.com/dp/B07VWK4FP3', [], 'amazon', 'comparison', 'surfans-f20', 'amazon-surfans-f20'],
    ['/comparison.html', 'https://www.amazon.com/dp/B0GYSDP7KT', [], 'amazon', 'comparison', 'shanling-m0-pura', 'amazon-shanling-m0-pura'],
    ['/comparison.html', 'https://www.ebay.com/itm/167696609797', [], 'ebay', 'comparison', 'echo-mini', 'ebay-echo-mini-titanium-gold'],
    ['/comparison.html', 'https://thehificat.com/products/fiio-snowsky-echo-mini', [], 'thehificat', 'comparison', 'echo-mini', 'thehificat-echo-mini'],
    ['/comparison.html', 'https://store.hiby.com/products/hiby-r1', [], 'hiby', 'comparison', 'hiby-r1', 'hiby-r1-official'],
    ['/comparison.html', 'https://store.shanling.com/Q2-Hi-Fi-Portable-Player-pd151167338.html', [], 'shanling', 'comparison', 'shanling-q2', 'shanling-q2-official'],
    ['/comparison.html', 'https://fosiaudio.com/products/dap-neo-mp3-player', [], 'fosi-audio', 'comparison', 'fosi-dap-neo', 'fosi-dap-neo-official'],
    ['/comparison.html', 'https://www.hidizs.net/products/hidizs-ap30-music-boy-the-truly-wearable-palm-sized-hi-res-music-player', [], 'hidizs', 'comparison', 'hidizs-ap30', 'hidizs-ap30-official'],
    ['/install.html', 'https://s.click.aliexpress.com/e/_c3RytQbH', ['footer'], 'aliexpress', 'footer', 'echo', 'pandag-store'],
    ['/docs.html', 'https://aliexpress.com/item/hiby-r1', [], 'aliexpress', 'other', 'hiby-r1'],
  ];
  for (const [path, href, selectors, retailer, placement, product, offer] of cases) {
    const session = visit({ location: new URL(site + path) });
    clickLink(session, link(href + `?tag=${maker}-20#private`, {}, selectors));
    expectEvents(session, [['retailer_click', { retailer, placement, product, ...(offer && { offer }) }]], path);
  }
});

test('install and shopping navigation report only authored actions and placements', () => {
  const document = {
    title: docsTitle, referrer: 'https://search.example/',
    currentScript: { dataset: { domain, websiteId, paths: [...paths, '/es/'].join(',') } },
  };
  const home = visit({ document, location: new URL(site + '/es/') });
  for (const [href, cta, selectors] of [
    ['/install.html', 'install', ['header']],
    ['/install.html', 'install', ['.hero']],
    ['/install.html#get', 'install', ['#install']],
    ['#hardware-title', 'shop', ['.hero']],
    ['/install.html', 'private-user-input', ['header']],
    ['https://elsewhere.example/install.html', 'install', ['.hero']],
  ]) clickLink(home, link(href, { dataset: { cta } }, selectors));
  expectEvents(home, [
    ['site_cta', { action: 'install', placement: 'header' }],
    ['site_cta', { action: 'install', placement: 'hero' }],
    ['site_cta', { action: 'install', placement: 'home-install' }],
    ['site_cta', { action: 'shop', placement: 'hero' }],
    ['outbound_link', { category: 'reference', host: 'elsewhere.example', placement: 'hero' }],
  ], '/es/');

  // A player hub: its themes button and the comparison in its buy box.
  const hub = visit({
    document: { ...document, currentScript: { dataset: { domain, websiteId, paths: [...paths, '/echo-mini/'].join(',') } } },
    location: new URL(site + '/echo-mini/'),
  });
  clickLink(hub, link('#themes', { dataset: { cta: 'themes' } }, ['.hero']));
  clickLink(hub, link('/vs-fiio-mini.html', { dataset: { cta: 'compare' } }, ['.buy-box']));
  expectEvents(hub, [
    ['site_cta', { action: 'themes', placement: 'hero' }],
    ['site_cta', { action: 'compare', placement: 'buy-box' }],
  ], '/echo-mini/');

  const install = visit({ location: new URL(site + '/install.html') });
  clickLink(install, link('#manual-download', { dataset: { cta: 'manual' } }));
  clickLink(install, link('#get-player', { dataset: { cta: 'shop' } }));
  expectEvents(install, [
    ['site_cta', { action: 'manual', placement: 'install' }],
    ['site_cta', { action: 'shop', placement: 'install' }],
  ], '/install.html');
});

test('gallery analytics expose search outcomes and action mode without search terms', () => {
  const gallery = visit({ location: new URL(site + '/themes.html') });
  const event = `${brand}:theme-gallery-search`;
  gallery.emit(event, { detail: { results: 'empty', query: 'private-search' } });
  gallery.emit(event, { detail: { results: 'found', query: 'private-search' } });
  gallery.emit(event, { detail: { results: 'private-search' } });

  const theme = { theme: 'test-theme', themeVersion: '1.2.3', creator: 'test-creator', placement: 'gallery' };
  const themeCard = { dataset: { themeId: theme.theme, themeVersion: theme.themeVersion, themeCreator: theme.creator } };
  const galleryElement = { dataset: { mode: 'search' } };
  function galleryLink(href, attributes, screenImage = false) {
    const anchor = link(href, attributes);
    const ancestors = {
      '[data-theme-id]': themeCard, '#catalog-themes': galleryElement,
      'a.screen-image, a.desktop-shot': screenImage ? anchor : null,
    };
    anchor.closest = (selector) => ancestors[selector] ?? null;
    return anchor;
  }
  clickLink(gallery, galleryLink('/studio.html?theme=private-query'));
  clickLink(gallery, galleryLink('/studio/packs/test-theme-1.2.3.gtheme?token=private-query'));
  const rawRepository = repository.replace('github.com', 'raw.githubusercontent.com');
  clickLink(gallery, galleryLink(`${rawRepository}/main/site/assets/themes/test-theme.png`, {}, true));
  const button = galleryLink('/themes.html', { dataset: { themeAction: 'preview' } });
  click(gallery, { closest: (selector) => selector === '[data-theme-action]' ? button : null });
  galleryElement.dataset.mode = 'browse';
  const palette = galleryLink(`${brand}://theme?p=private-palette`, { dataset: { themeAction: 'companion' } });
  click(gallery, { closest: (selector) => ['[data-theme-action]', 'a[href]'].includes(selector) ? palette : null });
  galleryElement.dataset.mode = 'filter';
  const details = galleryLink('/themes.html', { dataset: { themeAction: 'details' } });
  click(gallery, { closest: (selector) => selector === '[data-theme-action]' ? details : null });
  gallery.emit('auxclick', {
    button: 1,
    target: { closest: (selector) => selector === 'a[href]' ? galleryLink(`${repository}/releases/download/v2.0.0/test-theme.gtheme`) : null },
  });
  expectEvents(gallery, [
    ['theme_search', { results: 'empty' }],
    ['theme_search', { results: 'found' }],
    ['theme_remix', { ...theme, mode: 'search' }],
    ['download', { ...theme, kind: 'theme', asset: 'test-theme-1.2.3.gtheme', platform: 'all', version: 'direct', host: domain, galleryMode: 'search' }],
    ['lightbox_open', { ...theme, image: 'test-theme.png', collection: 'themes', galleryMode: 'search' }],
    ['theme_click', { ...theme, action: 'preview', galleryMode: 'search' }],
    ['theme_click', { ...theme, action: 'companion', galleryMode: 'browse' }],
    ['theme_click', { ...theme, action: 'details', galleryMode: 'filter' }],
    ['download', { ...theme, kind: 'theme', asset: 'test-theme.gtheme', platform: 'all', version: 'v2.0.0', host: 'github.com', galleryMode: 'filter' }],
  ], '/themes.html');
  assert.doesNotMatch(JSON.stringify(gallery.calls), /private-/);
});

test('theme analytics identify showcase links and allow only public preview controls', () => {
  const page = visit({ location: new URL(site + '/themes.html') });
  const showcase = { dataset: { themeId: 'test-theme' } };
  const example = link('/studio.html?theme=private-query');
  example.closest = (selector) => ['.theme-showcase-block', '[data-theme-id]'].includes(selector) ? showcase : null;
  clickLink(page, example);
  const download = link(`${repository}/releases/download/v2.0.0/test-theme.gtheme`);
  download.closest = example.closest;
  clickLink(page, download);
  const preview = { dataset: { themeId: 'test-theme', mode: 'browse' } };
  const control = { tagName: 'SELECT', id: 'theme-preview-screen',
    closest: (selector) => ['[data-theme-id]', '#theme-preview'].includes(selector) ? preview : null };
  for (const value of ['now_playing', 'private-input']) {
    page.emit('change', { target: { ...control, value } });
  }
  page.emit('change', { target: { ...control, id: 'private-control', value: 'home' } });
  expectEvents(page, [
    ['theme_remix', { theme: 'test-theme', placement: 'example' }],
    ['download', { theme: 'test-theme', placement: 'example', kind: 'theme', asset: 'test-theme.gtheme', platform: 'all', version: 'v2.0.0', host: 'github.com' }],
    ['theme_preview_control', { theme: 'test-theme', placement: 'gallery', galleryMode: 'browse', control: 'screen', value: 'now_playing' }],
  ], '/themes.html');
  assert.doesNotMatch(JSON.stringify(page.calls), /private-/);
});

test('outbound links identify known destinations and link placement without sending paths', () => {
  const session = visit();
  const links = [
    [`${repository}/releases/tag/v1.0.0-beta.1`, 'github-releases', brand],
    [`${repository}/issues/new`, 'github-issues', brand],
    [`${repository}/blob/main/firmware/README.md`, 'github-source', brand],
    [`https://github.com/sponsors/${maker}`, 'sponsor', 'github-sponsors'],
    [`https://venmo.com/u/${maker}`, 'sponsor', 'venmo'],
    ['https://forum.fiio.com/note/showNoteContent.do', 'fiio', 'fiio-forum'],
    ['https://www.fiio.com/echo_parameters', 'fiio', 'fiio'],
    ['https://podium-echo.online/changelog', 'community', 'podium'],
    ['https://github.com/BasilSkyWalk/echopod/releases', 'community', 'echopod'],
    ['https://brnomt.github.io/reChord', 'community', 'rechord'],
    ['https://github.com/brnomt/ReChord', 'community', 'rechord'],
    ['https://reference.example/private', 'reference'],
    ['https://amazon.com.example/private', 'reference'],
    ['https://store.hiby.com/apps/help-center', 'reference'],
  ];
  for (const [href] of links) clickLink(session, link(href + '?token=private#secret', {}, ['footer']));
  for (const href of ['#internal', '/install.html', 'mailto:private@example.com', `blob:${site}/private`]) {
    clickLink(session, link(href));
  }
  expectEvents(session, links.map(([href, category, destination]) => ['outbound_link', {
    category, host: new URL(href).hostname, placement: 'footer', ...(destination && { destination }),
  }]));
});

test('preview tabs, copy controls, screenshots, and locale links send authored identifiers only', () => {
  const session = visit();
  const tabs = [['now-playing', 'spectrum'], ['themes', 'vice-86'], ['hardware', 'hw-home'], ['companion', 'c-dark'], ['', 'example']];
  for (const [deck, tab] of tabs) {
    const button = {
      dataset: { deckTab: tab },
      closest: (selector) => selector === '[data-deck]' ? { dataset: { deck } } : null,
    };
    click(session, { closest: (selector) => selector === '[data-deck-tab]' ? button : null });
  }
  click(session, { closest: (selector) => selector === '[data-copy]' ? { dataset: { copy: 'verify-command' }, textContent: 'secret command' } : null });
  clickLink(session, link('/assets/screens/home.png?cache=private#secret', {}, ['a.screen-image, a.desktop-shot']));
  clickLink(session, link('/assets/companion/library-dark.png#secret', {}, ['a.screen-image, a.desktop-shot']));
  clickLink(session, link('/assets/companion/readme.txt', {}, ['a.screen-image, a.desktop-shot']));
  for (const to of ['en', 'es', 'de', 'ja', 'fr', 'pt', 'zh']) {
    clickLink(session, link(to === 'en' ? '/' : `/${to}/?token=private#secret`, { hreflang: to }, ['.language-picker a[hreflang]']));
  }
  clickLink(session, link('/ru/', { hreflang: 'ru' }, ['.language-picker a[hreflang]']));
  clickLink(session, link('/es/', { hreflang: 'es', ariaCurrent: 'page' }, ['.language-picker a[hreflang]']));
  clickLink(session, link('/es/', { hreflang: 'es' }, []));
  expectEvents(session, [
    ...tabs.map(([deck, tab]) => ['preview_tab', { deck: deck || 'deck', tab }]),
    ['command_copy', { target: 'verify-command' }],
    ['lightbox_open', { image: 'home.png', collection: 'firmware' }],
    ['lightbox_open', { image: 'library-dark.png', collection: 'companion' }],
    ...['en', 'es', 'de', 'ja', 'fr', 'pt', 'zh'].map((to) => ['language_switch', { from: 'en', to }]),
  ]);
});

test('switching from a translated homepage records both languages', () => {
  const path = '/es/index.html';
  const session = visit({
    location: new URL(site + path),
    document: { title: docsTitle, referrer: 'https://search.example/', currentScript: {
      dataset: { domain, websiteId, paths: [...paths, path].join(',') },
    } },
  });
  clickLink(session, link('/', { hreflang: 'en' }, ['.language-picker a[hreflang]']));
  expectEvents(session, [['language_switch', { from: 'es', to: 'en' }]], path);
});

test('comparison selects accept only their fixed values on the comparison page', () => {
  const session = visit({ location: new URL(site + '/comparison.html') });
  const controls = {
    players: ['all', 'firmware', 'echo', 'mini', 'neo', 'rknano', 'y1', 'rockbox', 'hardware'],
    priority: ['even', 'library', 'session', 'audio', 'connection'],
  };
  const otherPage = visit();
  for (const [control, values] of Object.entries(controls)) {
    for (const value of [...values, 'private text', 'unknown-code']) {
      const target = { tagName: 'SELECT', id: `comparison-${control}`, value };
      session.emit('change', { target });
      otherPage.emit('change', { target });
    }
  }
  session.emit('change', { target: { tagName: 'INPUT', id: 'comparison-players', value: 'all' } });
  expectEvents(session, Object.entries(controls).flatMap(([control, values]) =>
    values.map((value) => ['comparison_filter', { control, value }])), '/comparison.html');
  expectEvents(otherPage, []);
});

test('the language builder bridge sends only its fixed action and a short normalized code', () => {
  const session = visit({ location: new URL(site + '/languages.html') });
  const otherPage = visit();
  for (const [action, code] of [
    ['load-starter', 'es'], ['download-pack', 'pt-BR'], ['download-pack', 'alice'], ['download-pack', 'en-ZX'],
    ['export-secret', 'es'],
    ['download-pack', 'contains user text'], ['download-pack', 'toolong99'],
    ['download-pack', 'x'], ['download-pack', 'es\n'], ['download-pack', 'es?private'],
  ]) {
    const event = { detail: { action, code, text: 'private translations', file: 'secret.pack' } };
    session.emit(languageBuilderEvent, event);
    otherPage.emit(languageBuilderEvent, event);
  }
  expectEvents(session, [
    ['language_builder', { action: 'load-starter', code: 'es' }],
    ['language_builder', { action: 'download-pack', code: 'pt-br' }],
    ['language_builder', { action: 'download-pack', code: 'custom' }],
    ['language_builder', { action: 'download-pack', code: 'custom' }],
  ], '/languages.html');
  expectEvents(otherPage, []);
});

function languageBuilder(digest) {
  const fields = new Map();
  const downloads = [];
  const session = visit({ location: new URL(site + '/languages.html') });
  const { environment } = session;
  Object.assign(environment, {
    Blob, TextEncoder, TextDecoder,
    setTimeout: (fn) => fn(),
    CustomEvent: class { constructor(type, { detail }) { Object.assign(this, { type, detail }); } },
    crypto: { subtle: { digest } },
  });
  Object.assign(environment.document, {
    getElementById: (id) => {
      if (!fields.has(id)) {
        const handlers = new Map();
        fields.set(id, {
          addEventListener: (type, handler) => handlers.set(type, handler),
          emit: (type, event) => handlers.get(type)(event),
          focus() {},
          scrollIntoView() {},
        });
      }
      return fields.get(id);
    },
    dispatchEvent: (event) => session.emit(event.type, event),
    createElement: () => ({ click() { downloads.push(this.download); }, remove() {} }),
    body: { append() {} },
  });
  for (const script of ['language-catalog-stable.js', 'language-catalog.js', 'language-packs.js']) {
    runInNewContext(readFileSync(new URL(`../site/${script}`, import.meta.url), 'utf8'), environment);
  }
  return { session, fields, downloads, environment };
}

test('the language builder recognizes every current firmware starter by its actual digest', async () => {
  const { session, fields, environment } = languageBuilder(async (_, bytes) => createHash('sha256').update(bytes).digest());
  const directory = new URL('../firmware/assets/lang/', import.meta.url);
  const { parseTranslation, buildPack } = environment.LanguagePacks;
  const codes = readdirSync(directory).filter(file => file.endsWith('.txt')).map(file => file.slice(0, -4));
  assert.ok(codes.includes('pl'));
  for (const code of codes) {
    const text = readFileSync(new URL(code + '.txt', directory), 'utf8');
    const name = parseTranslation(text)[environment.LANGUAGE_CATALOGUE.name_id];
    const pack = buildPack(code, name, text);
    const file = { size: pack.byteLength, arrayBuffer: async () => pack.buffer };
    await fields.get('pack-file').emit('change', { target: { files: [file] } });
    assert.equal(fields.get('edit-pack').disabled, false, code);
    fields.get('edit-pack').emit('click');
    await new Promise(resolve => setImmediate(resolve));
  }
  expectEvents(session, codes.map(code =>
    ['language_builder', { action: 'load-starter', code: code.toLowerCase() }]), '/languages.html');
});

test('the language builder reports downloaded packs and verified official imports', async () => {
  let digest = Buffer.alloc(32);
  const { session, fields, downloads, environment } = languageBuilder(async () => digest);

  environment.document.getElementById('language-code').value = 'es';
  environment.document.getElementById('language-name').value = 'Private language name';
  environment.document.getElementById('translation-text').value = 'STR_SETTINGS = Private translation';
  fields.get('language-builder').emit('submit', { preventDefault() {} });
  expectEvents(session, [], '/languages.html');
  assert.doesNotMatch(fields.get('pack-summary').textContent, /extra\.font|music fonts/);
  fields.get('download-pack').emit('click');
  assert.deepEqual(downloads, ['es.pack']);
  const downloadEvent = ['language_builder', { action: 'download-pack', code: 'es' }];
  expectEvents(session, [downloadEvent], '/languages.html');

  const pack = environment.LanguagePacks.buildPack('es', 'Español', '');
  const file = { size: pack.byteLength, arrayBuffer: async () => pack.buffer };
  await fields.get('pack-file').emit('change', { target: { files: [file] } });
  assert.doesNotMatch(fields.get('inspection-status').textContent, /extra\.font|music fonts/);
  fields.get('edit-pack').emit('click');
  await new Promise((resolve) => setImmediate(resolve));
  expectEvents(session, [downloadEvent], '/languages.html');

  digest = Buffer.from('ce5a07dddd8b65dec65b7e71b31d61827070ae44b42d23d4944d8e6cd930bd4e', 'hex');
  await fields.get('pack-file').emit('change', { target: { files: [file] } });
  fields.get('edit-pack').emit('click');
  await new Promise((resolve) => setImmediate(resolve));
  expectEvents(session, [
    downloadEvent,
    ['language_builder', { action: 'load-starter', code: 'es' }],
  ], '/languages.html');

  digest = Buffer.from('f81b54b28f6a482134aab2e23db4b3ff7a0fcd0cd6ceb6747f0ee47442ad8ba1', 'hex');
  await fields.get('pack-file').emit('change', { target: { files: [file] } });
  fields.get('edit-pack').emit('click');
  await new Promise((resolve) => setImmediate(resolve));
  expectEvents(session, [
    downloadEvent,
    ['language_builder', { action: 'load-starter', code: 'es' }],
    ['language_builder', { action: 'load-starter', code: 'es' }],
  ], '/languages.html');

  fields.get('language-code').value = 'pl';
  fields.get('language-name').value = 'Polski';
  fields.get('translation-text').value = 'STR_CHIP_VOL = Głośność';
  fields.get('language-builder').emit('submit', { preventDefault() {} });
  const stableFontHelp = /needs .*extra\.font.*USB.*Companion.*python3 tools\/echo_sync\.py/;
  const extraFontHelp = new RegExp(`needs music fonts.*Companion.*${domain}/fonts.*${identity.id}\\.FNT`);
  assert.match(fields.get('pack-summary').textContent, extraFontHelp);
  assert.equal(fields.get('download-pack').disabled, false);
  const polish = environment.LanguagePacks.buildPack('pl', 'Polski', 'STR_CHIP_VOL = Głośność');
  const polishFile = { size: polish.byteLength, arrayBuffer: async () => polish.buffer };
  await fields.get('pack-file').emit('change', { target: { files: [polishFile] } });
  assert.match(fields.get('inspection-status').textContent, extraFontHelp);
  assert.equal(fields.get('edit-pack').disabled, false);

  const firmware = fields.get('language-firmware');
  firmware.value = 'stable';
  firmware.emit('change');
  assert.equal(fields.get('edit-pack').disabled, true);
  assert.equal(fields.get('download-pack').disabled, true);
  await fields.get('pack-file').emit('change', { target: { files: [polishFile] } });
  assert.match(fields.get('inspection-status').textContent, /different firmware template/);

  const stable = environment.LanguagePacks.buildPack('pl', 'Polski', 'STR_CHIP_VOL = Głośność', environment.LANGUAGE_STABLE_CATALOGUE);
  const stableFile = { size: stable.byteLength, arrayBuffer: async () => stable.buffer };
  await fields.get('pack-file').emit('change', { target: { files: [stableFile] } });
  assert.match(fields.get('inspection-status').textContent, stableFontHelp);
  assert.equal(fields.get('edit-pack').disabled, false);
});

test('creator referrals persist per visit and only attach to download and Studio export events', () => {
  const values = new Map();
  const sessionStorage = { getItem: (key) => values.get(key), setItem: (key, value) => values.set(key, value) };
  const arrival = visit({ location: new URL(`${site}/themes.html?ref=Pocket_Scope`), sessionStorage });
  expectEvents(arrival, [], '/themes.html');
  const studio = visit({ location: new URL(`${site}/studio.html#p=opaque&ref=invalid%20handle`), sessionStorage });
  studio.emit(studioEvent, { detail: { name: 'studio_export', format: 'gtheme', private: 'local-file' } });
  studio.emit(studioEvent, { detail: { name: 'theme_share', format: 'link' } });
  studio.emit(studioEvent, { detail: { name: 'studio_export', format: 'local-file' } });
  clickLink(studio, link('/download/test.gtheme'));
  expectEvents(studio, [
    ['studio_export', { format: 'gtheme', ref: 'pocket_scope' }],
    ['theme_share', { format: 'link', ref: 'pocket_scope' }],
    ['download', { kind: 'theme', asset: 'test.gtheme', platform: 'all', version: 'direct', placement: 'other', ref: 'pocket_scope' }],
  ], '/studio.html');
  assert.doesNotMatch(JSON.stringify(studio.calls), /opaque|local-file|invalid/);
});

test('Studio exports and shares accept only a public catalog theme and its metadata', () => {
  const studio = visit({ location: new URL(`${site}/studio.html?theme=private-query#p=private-palette`) });
  const catalog = { themeId: 'test-theme', themeVersion: '1.2.3', themeCreator: 'test-creator' };
  studio.emit(studioEvent, { detail: { name: 'studio_export', format: 'gtheme', ...catalog, filename: 'private-file' } });
  studio.emit(studioEvent, { detail: { name: 'theme_share', format: 'companion', ...catalog } });
  studio.emit(studioEvent, { detail: { name: 'studio_export', format: 'source',
    themeId: 'invalid theme', themeVersion: '9.9.9', themeCreator: 'private-creator' } });
  expectEvents(studio, [
    ['studio_export', { format: 'gtheme', theme: 'test-theme', themeVersion: '1.2.3', creator: 'test-creator' }],
    ['theme_share', { format: 'companion', theme: 'test-theme', themeVersion: '1.2.3', creator: 'test-creator' }],
    ['studio_export', { format: 'source' }],
  ], '/studio.html');
  assert.doesNotMatch(JSON.stringify(studio.calls), /private-/);
});

test('referral handles reject invalid characters and are never stored when tracking is disabled', () => {
  for (const handle of ['a', 'a'.repeat(33), 'email@example.org', 'path/name', 'name\n', 'name ']) {
    const sessionStorage = { getItem: () => handle, setItem: () => assert.fail('invalid ref stored') };
    const session = visit({ location: new URL(`${site}/studio.html?ref=${encodeURIComponent(handle)}`), sessionStorage });
    session.emit(studioEvent, { detail: { name: 'theme_share', format: 'link' } });
    expectEvents(session, [['theme_share', { format: 'link' }]], '/studio.html');
  }
  const sessionStorage = { getItem: () => assert.fail('opt-out read'), setItem: () => assert.fail('opt-out write') };
  const disabled = visit({ location: new URL(`${site}/studio.html?ref=valid`), navigator: { doNotTrack: '1' }, sessionStorage });
  assert.equal(disabled.calls.length, 0);
});


test('shared theme links attribute only the sanitized handle, even when session storage is unavailable', () => {
  const session = visit({
    location: new URL(`${site}/studio.html#p=palette_token&ref=Mix_Tape`),
    sessionStorage: { getItem: () => { throw new Error('storage unavailable'); } },
  });
  session.emit(studioEvent, { detail: { name: 'theme_share', format: 'companion' } });
  expectEvents(session, [['theme_share', { format: 'companion', ref: 'mix_tape' }]], '/studio.html');
  assert.doesNotMatch(JSON.stringify(session.calls), /palette_token/);
});

test('player-scoped routes preserve placements, comparison controls, and per-target firmware platforms', () => {
  const scopedPaths = [
    '/fosi-dap-neo/comparison.html',
    '/echo-mini/install.html',
    '/fosi-dap-neo/hardware.html',
    '/echo/firmware.html',
  ];
  const makeDoc = () => ({
    title: docsTitle,
    referrer: 'https://search.example/',
    currentScript: { dataset: { domain, websiteId, paths: [...paths, ...scopedPaths].join(',') } },
  });

  const comparison = visit({ document: makeDoc(), location: new URL(`${site}/fosi-dap-neo/comparison.html`) });
  for (const value of ['neo', 'y1', 'rockbox']) {
    comparison.emit('change', { target: { tagName: 'SELECT', id: 'comparison-players', value } });
  }
  clickLink(comparison, link('https://www.amazon.com/dp/B0HHD6NKCF'));
  expectEvents(comparison, [
    ['comparison_filter', { control: 'players', value: 'neo' }],
    ['comparison_filter', { control: 'players', value: 'y1' }],
    ['comparison_filter', { control: 'players', value: 'rockbox' }],
    ['retailer_click', { retailer: 'amazon', placement: 'comparison', product: 'fosi-dap-neo', offer: 'amazon-fosi-dap-neo' }],
  ], '/fosi-dap-neo/comparison.html');

  const install = visit({ document: makeDoc(), location: new URL(`${site}/echo-mini/install.html`) });
  const releases = `${repository}/releases/download/v1.1.0-alpha.1/`;
  const imgCases = [
    ['ECHOECHO.img', 'echo'],
    [identity.update_file, 'echo'],
    ['GNRECHO.IMG', 'echo'],
    [identity.mini.update_file, 'echo-mini-512'],
    ['MINIV898.IMG', 'echo-mini-512'],
    [identity.mini_8gb.update_file, 'echo-mini-8gb'],
    [identity.mini_8gb.stock_install_file, 'echo-mini-8gb'],
    [identity.fosi_neo.update_file, 'fosi-neo'],
    ['DP3_V898.IMG', 'fosi-neo'],
  ];
  for (const [file] of imgCases) clickLink(install, link(releases + file));
  expectEvents(install, imgCases.map(([asset, platform]) => [
    'download', { kind: 'firmware', asset, platform, version: 'v1.1.0-alpha.1', placement: 'install' },
  ]), '/echo-mini/install.html');

  const hardware = visit({ document: makeDoc(), location: new URL(`${site}/fosi-dap-neo/hardware.html`) });
  clickLink(hardware, link('https://fosiaudio.com/products/dap-neo-mp3-player'));
  expectEvents(hardware, [
    ['retailer_click', { retailer: 'fosi-audio', placement: 'hardware', product: 'fosi-dap-neo', offer: 'fosi-dap-neo-official' }],
  ], '/fosi-dap-neo/hardware.html');

  const firmware = visit({ document: makeDoc(), location: new URL(`${site}/echo/firmware.html`) });
  clickLink(firmware, link('/install.html', { dataset: { cta: 'install' } }, ['.page-intro']));
  expectEvents(firmware, [
    ['site_cta', { action: 'install', placement: 'features-intro' }],
  ], '/echo/firmware.html');
});

test('accessory reporting only accepts published categories and drops search terms', () => {
  const session = visit({ location: new URL(site + '/choose-a-player.html') });
  for (const accessory of ['microsd', 'private@example.org']) {
    clickLink(session, link('https://www.amazon.com/s?k=private', { dataset: { accessory } }, ['.buying-guide']));
  }
  expectEvents(session, [['retailer_click', {
    retailer: 'amazon', placement: 'buying-guide', product: 'microsd', offer: 'amazon-search',
  }]], '/choose-a-player.html');
});
