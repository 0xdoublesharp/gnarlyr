import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { runInNewContext } from 'node:vm';

const configSource = readFileSync(new URL('../site/players-config.js', import.meta.url), 'utf8');
const source = readFileSync(new URL('../site/site.js', import.meta.url), 'utf8');
const stableTag = configSource.match(/"tag": "(v1\.0\.\d+)"/)[1];
const publishedSource = execFileSync('python3', ['-B', '-c', `
from publish_site import SITE, site_script
import sys
sys.stdout.buffer.write(site_script((SITE / 'site.js').read_bytes(), (SITE / 'players-config.js').read_bytes()))
`], { cwd: new URL('../tools/', import.meta.url), encoding: 'utf8' });
const identity = JSON.parse(readFileSync(new URL('../firmware/identity.json', import.meta.url), 'utf8'));
const brand = identity.name.toLowerCase();
const maker = identity.manufacturer.toLowerCase();
const siteOrigin = `https://${brand}.com`;
const repoReleases = `https://github.com/0x${maker}/${brand}/releases`;
const playerStorageKey = `${brand}.player`;
const targetStorageKey = `${brand}.playerTarget`;
const playerApiName = `${brand}Player`;
const releasesApiName = `${brand}Releases`;
const configGlobalName = `${identity.name.toUpperCase()}_PLAYERS_CONFIG`;
const mini512Image = identity.mini.update_file;
const mini512StockImage = identity.mini.stock_install_file;
const mini8gbImage = identity.mini_8gb.update_file;
const mini8gbStockImage = identity.mini_8gb.stock_install_file;
const neoImage = identity.fosi_neo.update_file;
const neoStockImage = identity.fosi_neo.stock_install_file;
const mini512Alias = identity.mini.id.toLowerCase();
const mini512StockAlias = mini512StockImage.replace(/\.img$/i, '').toLowerCase();
const mini8gbAlias = identity.mini_8gb.id.toLowerCase();
const neoStockAlias = neoStockImage.replace(/\.img$/i, '').toLowerCase();
const brandName = identity.name;
const playerChangeEvent = `${brand}:playerchange`;
const shopTag = `tag=${brand}-20`;

class FakeClassList {
  constructor(initial = '') {
    this.set = new Set(initial ? initial.trim().split(/\s+/).filter(Boolean) : []);
  }
  add(...names) { names.forEach((n) => this.set.add(n)); }
  remove(...names) { names.forEach((n) => this.set.delete(n)); }
  contains(name) { return this.set.has(name); }
  toggle(name, force) {
    if (force === undefined) {
      if (this.set.has(name)) { this.set.delete(name); return false; }
      this.set.add(name); return true;
    }
    if (force) { this.set.add(name); return true; }
    this.set.delete(name); return false;
  }
  toString() { return [...this.set].join(' '); }
}

class FakeElement {
  constructor(tag, attrs = {}) {
    this.tagName = tag.toUpperCase();
    this.attrs = {};
    this.dataset = {};
    this.children = [];
    this.parentElement = null;
    this.hidden = false;
    this.textContent = '';
    this.classList = new FakeClassList(attrs.class || '');
    this.listeners = new Map();
    this.focused = false;
    for (const [k, v] of Object.entries(attrs)) {
      if (k === 'class') continue;
      if (k === 'hidden') { this.hidden = true; continue; }
      this.setAttribute(k, v);
    }
  }
  get id() { return this.attrs.id || ''; }
  get className() { return this.classList.toString(); }
  set className(value) { this.classList = new FakeClassList(value || ''); }
  get firstChild() { return this.children[0] || null; }
  append(...nodes) {
    for (const node of nodes) {
      node.parentElement = this;
      this.children.push(node);
    }
  }
  after(node) {
    const siblings = this.parentElement.children;
    node.parentElement = this.parentElement;
    siblings.splice(siblings.indexOf(this) + 1, 0, node);
  }
  removeChild(node) {
    const idx = this.children.indexOf(node);
    if (idx >= 0) {
      this.children.splice(idx, 1);
      node.parentElement = null;
    }
  }
  replaceChildren(...nodes) {
    for (const child of this.children) child.parentElement = null;
    this.children = [];
    this.append(...nodes);
  }
  setAttribute(name, value) {
    if (name === 'class') {
      this.className = String(value);
      return;
    }
    this.attrs[name] = String(value);
    if (name.startsWith('data-')) {
      const prop = name.slice(5).replace(/-([a-z])/g, (_, ch) => ch.toUpperCase());
      this.dataset[prop] = String(value);
    }
  }
  getAttribute(name) { return Object.hasOwn(this.attrs, name) ? this.attrs[name] : null; }
  hasAttribute(name) { return Object.hasOwn(this.attrs, name); }
  removeAttribute(name) { delete this.attrs[name]; }
  addEventListener(type, fn) {
    const list = this.listeners.get(type) || [];
    list.push(fn);
    this.listeners.set(type, list);
  }
  click(event = {}) { return this.dispatch('click', { button: 0, ...event }); }
  dispatch(type, event) {
    let prevented = false;
    const evt = {
      preventDefault() { prevented = true; },
      get defaultPrevented() { return prevented; },
      ...event,
    };
    for (const fn of this.listeners.get(type) || []) fn(evt);
    return evt;
  }
  focus() { this.focused = true; }
  matches(selector) {
    const parts = selector.split(',').map((s) => s.trim());
    return parts.some((part) => this._matchSingle(part));
  }
  _matchSingle(part) {
    if (part.includes(' ')) {
      const tokens = part.split(/\s+/);
      if (!this._matchAtom(tokens[tokens.length - 1])) return false;
      let cur = this.parentElement;
      for (let i = tokens.length - 2; i >= 0; i--) {
        while (cur && !cur._matchAtom(tokens[i])) cur = cur.parentElement;
        if (!cur) return false;
        cur = cur.parentElement;
      }
      return true;
    }
    return this._matchAtom(part);
  }
  _matchAtom(atom) {
    let rest = atom;
    const id = atom.match(/^#([a-z0-9_-]+)/i);
    if (id && this.getAttribute('id') !== id[1]) return false;
    const tagMatch = rest.match(/^[a-z0-9-]+/i);
    if (tagMatch) {
      if (this.tagName !== tagMatch[0].toUpperCase()) return false;
      rest = rest.slice(tagMatch[0].length);
    }
    for (const m of rest.matchAll(/\.([a-z0-9_-]+)/gi)) {
      if (!this.classList.contains(m[1])) return false;
    }
    for (const m of rest.matchAll(/\[([^=^\]]+)(?:(\^?=)"([^"]*)")?\]/g)) {
      const [, attr, op, expected] = m;
      const actual = this.getAttribute(attr);
      if (actual === null) return false;
      if (op === '=' && actual !== expected) return false;
      if (op === '^=' && !actual.startsWith(expected)) return false;
    }
    return true;
  }
  closest(selector) {
    let cur = this;
    while (cur) {
      if (cur.matches(selector)) return cur;
      cur = cur.parentElement;
    }
    return null;
  }
  querySelectorAll(selector) {
    const out = [];
    const walk = (node) => {
      for (const child of node.children) {
        if (child.matches(selector)) out.push(child);
        walk(child);
      }
    };
    walk(this);
    return out;
  }
  querySelector(selector) { return this.querySelectorAll(selector)[0] || null; }
  collectText() {
    return [this.textContent, ...this.children.map((c) => c.collectText())].filter(Boolean).join(' ');
  }
}

function bootSite({
  href = `${siteOrigin}/hardware.html`,
  storage = new Map(),
  session = new Map(),
  throwStorage = false,
  loadConfig = true,
  lang = 'en',
  customConfig = null,
  fetchImpl = undefined,
  buildDom,
}) {
  const root = new FakeElement('html');
  root.lang = lang;
  const body = new FakeElement('body');
  root.append(body);
  buildDom(body);

  const url = new URL(href);
  const replacedUrls = [];
  const dispatched = [];
  const navigations = [];
  const docListeners = new Map();
  const winListeners = new Map();

  const document = {
    documentElement: root,
    body,
    createElement: (tag) => new FakeElement(tag),
    querySelector: (s) => root.querySelector(s),
    querySelectorAll: (s) => root.querySelectorAll(s),
    getElementById: (id) => root.querySelectorAll('[id]').find((n) => n.id === id) || null,
    addEventListener: (t, fn) => {
      const list = docListeners.get(t) || [];
      list.push(fn);
      docListeners.set(t, list);
    },
    dispatchEvent: (evt) => {
      dispatched.push(evt);
      for (const listener of docListeners.get(evt.type) || []) listener(evt);
      return true;
    },
  };

  const localStorage = throwStorage
    ? {
      getItem() { throw new Error('denied'); },
      setItem() { throw new Error('denied'); },
    }
    : {
      getItem: (k) => (storage.has(k) ? storage.get(k) : null),
      setItem: (k, v) => { storage.set(k, String(v)); },
    };

  const sessionStorage = throwStorage
    ? {
      getItem() { throw new Error('denied'); },
      setItem() { throw new Error('denied'); },
    }
    : {
      getItem: (k) => (session.has(k) ? session.get(k) : null),
      setItem: (k, v) => { session.set(k, String(v)); },
    };

  const location = {
    get href() { return url.href; },
    get protocol() { return url.protocol; },
    get search() { return url.search; },
    get hash() { return url.hash; },
    get pathname() { return url.pathname; },
    assign(next) { navigations.push(new URL(next, url).href); },
  };

  const history = {
    replaceState: (_state, _title, next) => {
      replacedUrls.push(next);
      const updated = new URL(next, url.origin);
      url.pathname = updated.pathname;
      url.search = updated.search;
      url.hash = updated.hash;
    },
  };

  const window = {
    addEventListener: (t, fn) => {
      const list = winListeners.get(t) || [];
      list.push(fn);
      winListeners.set(t, list);
    },
    location,
  };

  const env = {
    window,
    document,
    location,
    history,
    localStorage,
    sessionStorage,
    URL,
    URLSearchParams,
    CustomEvent: class CustomEvent { constructor(type, init = {}) { this.type = type; this.detail = init.detail; } },
    Element: FakeElement,
    HTMLDetailsElement: class HTMLDetailsElement {},
    setTimeout,
    clearTimeout,
  };
  if (fetchImpl) env.fetch = fetchImpl;
  env.globalThis = env;
  if (customConfig) {
    env[configGlobalName] = customConfig;
  } else if (loadConfig) {
    runInNewContext(configSource, env);
  }
  runInNewContext(loadConfig && !customConfig ? source : publishedSource, env);
  function changeHash(hash) {
    url.hash = hash;
    for (const listener of winListeners.get('hashchange') || []) listener();
  }
  return { env, window, document, storage, session, replacedUrls, dispatched, navigations, changeHash };
}

test('player switcher resolves ?player= aliases, updates panels/cards/links, and persists to localStorage', () => {
  const storage = new Map();
  let btns;
  let panels;
  let cards;
  let cta;

  const { window, replacedUrls, dispatched } = bootSite({
    href: `${siteOrigin}/hardware.html?player=mini`,
    storage,
    buildDom(body) {
      const switcher = new FakeElement('div', { 'data-player-switcher': '' });
      btns = ['echo', 'echo-mini', 'fosi-neo'].map((p) => {
        const b = new FakeElement('button', { type: 'button', 'data-player-choice': p });
        switcher.append(b);
        return b;
      });
      panels = ['echo', 'echo-mini', 'fosi-neo'].map((p) => new FakeElement('div', { 'data-player-panel': p }));
      cards = ['echo', 'echo-mini', 'fosi-neo'].map((p) => new FakeElement('article', { 'data-player-card': p }));
      cta = new FakeElement('a', {
        href: 'install.html',
        'data-player-href-echo': 'install.html#echo',
        'data-player-href-echo-mini': 'install.html#echo-mini-512',
        'data-player-href-fosi-neo': 'install.html#fosi-neo',
      });
      body.append(switcher, ...panels, ...cards, cta);
    },
  });

  // ?player=mini normalizes to echo-mini
  assert.equal(window[playerApiName].get(), 'echo-mini');
  assert.equal(storage.get(playerStorageKey), 'echo-mini');
  assert.equal(panels[0].hidden, true);
  assert.equal(panels[1].hidden, false);
  assert.equal(panels[2].hidden, true);
  assert.equal(cards[1].classList.contains('is-selected'), true);
  assert.equal(cta.getAttribute('href'), 'install.html#echo-mini-512');

  // Clicking Fosi Audio DAP Neo updates UI, storage, URL, and emits event
  btns[2].click();
  assert.equal(window[playerApiName].get(), 'fosi-neo');
  assert.equal(storage.get(playerStorageKey), 'fosi-neo');
  assert.equal(panels[2].hidden, false);
  assert.equal(panels[1].hidden, true);
  assert.equal(btns[2].getAttribute('aria-pressed'), 'true');
  assert.equal(btns[1].getAttribute('aria-pressed'), 'false');
  assert.equal(cards[2].classList.contains('is-selected'), true);
  assert.equal(cta.getAttribute('href'), 'install.html#fosi-neo');
  assert.equal(replacedUrls.at(-1), '/hardware.html?player=fosi-neo');
  assert.equal(dispatched.at(-1).detail.player, 'fosi-neo');
});

test('install model guides restore remembered player and switch cleanly', () => {
  const storage = new Map([[playerStorageKey, 'fosi-neo'], [targetStorageKey, 'fosi-neo']]);
  let guides;
  let links;

  const { window } = bootSite({
    href: `${siteOrigin}/install.html`,
    storage,
    buildDom(body) {
      const picker = new FakeElement('nav', { class: 'player-picker' });
      links = ['echo', 'echo-mini-512', 'echo-mini-8gb', 'fosi-neo'].map((id) => {
        const a = new FakeElement('a', { href: `#${id}` });
        picker.append(a);
        return a;
      });
      guides = ['echo', 'echo-mini-512', 'echo-mini-8gb', 'fosi-neo'].map((id) =>
        new FakeElement('section', { class: 'model-guide', id }),
      );
      body.append(picker, ...guides);
    },
  });

  assert.equal(window[playerApiName].get(), 'fosi-neo');
  assert.equal(guides[3].classList.contains('is-active'), true);
  assert.equal(guides[0].classList.contains('is-active'), false);
  assert.equal(links[3].getAttribute('aria-current'), 'page');

  links[2].click();
  assert.equal(window[playerApiName].get(), 'echo-mini');
  assert.equal(window[playerApiName].getTarget(), 'echo-mini-8gb');
  assert.equal(guides[2].classList.contains('is-active'), true);
  assert.equal(guides[3].classList.contains('is-active'), false);
});

test('docs player guide activates fosi-neo cleanly even when localStorage throws', () => {
  let neoOnly;
  let echoAndNeo;
  let miniOnly;
  let echoFig;

  const { window } = bootSite({
    href: `${siteOrigin}/docs.html?player=fosi-neo`,
    throwStorage: true,
    loadConfig: false,
    buildDom(body) {
      const main = new FakeElement('main', { 'data-player-guide': 'echo' });
      for (const p of ['echo', 'echo-mini', 'fosi-neo']) {
        main.append(new FakeElement('a', { href: `docs.html?player=${p}`, 'data-guide-player': p }));
      }
      neoOnly = new FakeElement('section', { 'data-guide-model': 'fosi-neo', hidden: true });
      echoAndNeo = new FakeElement('div', { 'data-guide-model': 'echo fosi-neo' });
      miniOnly = new FakeElement('section', { 'data-guide-model': 'echo-mini', hidden: true });
      echoFig = new FakeElement('figure');
      main.append(neoOnly, echoAndNeo, miniOnly, echoFig);
      body.append(main);
    },
  });

  assert.equal(window[playerApiName].get(), 'fosi-neo');
  assert.equal(neoOnly.hidden, false);
  assert.equal(echoAndNeo.hidden, false);
  assert.equal(miniOnly.hidden, true);
  assert.equal(echoFig.hidden, true);
});

test('declarative data-player-view, data-player-only, routes, fields, and auto-switchers work from config', () => {
  let switcher;
  let viewEchoNeo;
  let onlyMini512;
  let onlyMini8gb;
  let routeInstall;
  let routeDocs;
  let routeHub;
  let screenSlot;

  const { window } = bootSite({
    href: `${siteOrigin}/players.html?player=echo-mini-8gb`,
    buildDom(body) {
      switcher = new FakeElement('div', { 'data-player-switcher': 'auto' });
      const tabs = new FakeElement('div', { class: 'player-switcher-tabs' });
      switcher.append(tabs);
      viewEchoNeo = new FakeElement('div', { 'data-player-view': 'echo fosi-neo' });
      onlyMini512 = new FakeElement('div', { 'data-player-only': 'echo-mini-512' });
      onlyMini8gb = new FakeElement('div', { 'data-player-only': 'echo-mini-8gb' });
      routeInstall = new FakeElement('a', { href: 'install.html', 'data-player-route': 'install' });
      routeDocs = new FakeElement('a', { href: 'docs.html', 'data-player-route': 'docs' });
      routeHub = new FakeElement('a', { href: '/echo/', 'data-player-route': 'hub' });
      screenSlot = new FakeElement('span', { 'data-player-field': 'screen.label' });
      body.append(switcher, viewEchoNeo, onlyMini512, onlyMini8gb, routeInstall, routeDocs, routeHub, screenSlot);
    },
  });

  // Auto-generated pills match all players in players-config.js
  const pills = switcher.querySelectorAll('[data-player-choice]');
  assert.equal(pills.length, 3);
  assert.deepEqual(pills.map((p) => p.dataset.playerChoice), ['echo', 'echo-mini', 'fosi-neo']);

  // Target-scoped views distinguish echo-mini-8gb from echo-mini-512
  assert.equal(window[playerApiName].get(), 'echo-mini');
  assert.equal(window[playerApiName].getTarget(), 'echo-mini-8gb');
  assert.equal(viewEchoNeo.hidden, true);
  assert.equal(onlyMini512.hidden, true);
  assert.equal(onlyMini8gb.hidden, false);
  assert.equal(routeInstall.getAttribute('href'), 'install.html#echo-mini-8gb');
  assert.equal(routeDocs.getAttribute('href'), 'docs.html?player=echo-mini');
  // The homepage's "Open your player's page" follows the choice to that player's hub.
  assert.equal(routeHub.getAttribute('href'), '/echo-mini/');
  assert.equal(screenSlot.textContent, '320 × 170');

  // Switching to fosi-neo updates declarative views, routes, and fields
  pills[2].click();
  assert.equal(viewEchoNeo.hidden, false);
  assert.equal(onlyMini8gb.hidden, true);
  assert.equal(routeInstall.getAttribute('href'), 'install.html#fosi-neo');
  assert.equal(routeDocs.getAttribute('href'), 'docs.html?player=fosi-neo');
  assert.equal(routeHub.getAttribute('href'), '/fosi-dap-neo/');
  assert.equal(screenSlot.textContent, '320 × 240');
});

test('ECHO offers two identically named images with their own versions, checksums and release notes', async () => {
  const stable = 'v1.0.2';
  const alpha = 'v1.1.0-alpha';
  const entry = (tag) => ({
    tag_name: tag, prerelease: tag === alpha, draft: false, html_url: `${repoReleases}/tag/${tag}`,
    assets: ['ECHOECHO.img', 'SHA256SUMS'].map(name => ({
      name, browser_download_url: `${repoReleases}/download/${tag}/${name}`,
    })),
  });
  const primary = new FakeElement('article', { 'data-player-release-box': 'echo', 'data-release-mode': 'hydrate' });
  const preview = new FakeElement('article', { 'data-player-preview-box': 'echo' });
  const pill = new FakeElement('span', { 'data-player-preview-pill': 'echo' });
  const badges = new FakeElement('div', { 'data-player-release-badges': 'echo' });
  for (const attr of ['download', 'checksum', 'notes']) primary.append(new FakeElement('a', { ['data-release-' + attr]: '' }));
  const { window } = bootSite({
    href: `${siteOrigin}/install.html`,
    buildDom(body) { body.append(primary, preview, pill, badges); },
  });
  const releases = window[releasesApiName];
  for (const tags of [[alpha, stable], [stable, alpha]]) {
    await releases.refresh({ releases: tags.map(entry) });
    assert.equal(releases.get('echo').primary.tag, stable);
    assert.deepEqual(badges.children.map(el => el.textContent), [stable + ' Stable', alpha + ' Preview']);
    assert.equal(pill.textContent, alpha + ' Preview');
    for (const [box, version] of [[primary, stable], [preview, alpha]]) {
      const links = box.querySelectorAll('a');
      assert.equal(links[0].textContent, `Download ${version} ↓`);
      assert.equal(links[0].getAttribute('href'), `${repoReleases}/download/${version}/ECHOECHO.img`);
      assert.equal(links[1].getAttribute('href'), `${repoReleases}/download/${version}/SHA256SUMS`);
      assert.equal(links[2].getAttribute('href'), `${repoReleases}/tag/${version}`);
    }
  }
  const config = runInNewContext(`${configSource}; ${configGlobalName};`, {});
  assert.ok(preview.collectText().includes(`Try ${config.tracks['1.1'].highlights}.`));
  assert.ok(preview.collectText().includes('Give feedback ↗'));
  await releases.refresh({ releases: [entry(stable)] });
  assert.equal(pill.hidden, true);
  assert.ok(!preview.collectText().includes('Download ' + alpha));

  // The two editions come from the player's tracks, not its id.
  config.players.find(player => player.id === 'echo').tracks = ['1.0'];
  const single = new FakeElement('article', { 'data-player-preview-box': 'echo' });
  const other = bootSite({ href: `${siteOrigin}/install.html`, customConfig: config, buildDom(body) { body.append(single); } });
  await other.window[releasesApiName].refresh({ releases: [alpha, stable].map(entry) });
  assert.ok(single.collectText().includes(alpha));
  assert.ok(!single.collectText().includes('Try '));
});

test('per-player release resolver handles independent stable vs 1.1.0-alpha.1 prerelease and asset matching', async () => {
  let echoBadges;
  let mini512Badges;
  let neoBadges;
  let echoBox;
  let echoHeading;
  let echoDownload;
  let echoPreviewBox;
  let mini512Box;
  let mini8gbBox;
  let mini8gbStockNotice;
  let neoBox;
  let neoSummary;

  const mockGitHubReleases = [
    // Non-firmware desktop release must be ignored
    {
      tag_name: 'desktop-v1.0.0-rc.3',
      prerelease: true,
      draft: false,
      html_url: `${repoReleases}/tag/desktop-v1.0.0-rc.3`,
      assets: [
        { name: `${brand}-desktop-macos-arm64.dmg`, browser_download_url: `${repoReleases}/download/desktop-v1.0.0-rc.3/${brand}-desktop-macos-arm64.dmg` },
      ],
    },
    // Draft release must be ignored
    {
      tag_name: 'v1.2.0-alpha.1',
      prerelease: true,
      draft: true,
      html_url: `${repoReleases}/tag/v1.2.0-alpha.1`,
      assets: [
        { name: neoImage, browser_download_url: `${repoReleases}/download/v1.2.0-alpha.1/${neoImage}` },
      ],
    },
    // Upcoming multi-player 1.1.0-alpha.1 prerelease
    {
      tag_name: 'v1.1.0-alpha.1',
      prerelease: true,
      draft: false,
      published_at: '2026-12-10T00:00:00Z',
      html_url: `${repoReleases}/tag/v1.1.0-alpha.1`,
      assets: [
        { name: 'GNRECHO.IMG', browser_download_url: `${repoReleases}/download/v1.1.0-alpha.1/GNRECHO.IMG` },
        { name: mini512Image, browser_download_url: `${repoReleases}/download/v1.1.0-alpha.1/${mini512Image}` },
        { name: mini512StockImage, browser_download_url: `${repoReleases}/download/v1.1.0-alpha.1/${mini512StockImage}` },
        { name: mini8gbImage, browser_download_url: `${repoReleases}/download/v1.1.0-alpha.1/${mini8gbImage}` },
        { name: mini8gbStockImage },
        { name: neoImage, browser_download_url: `${repoReleases}/download/v1.1.0-alpha.1/${neoImage}` },
        { name: neoStockImage, browser_download_url: `${repoReleases}/download/v1.1.0-alpha.1/${neoStockImage}` },
        { name: 'SHA256SUMS', browser_download_url: `${repoReleases}/download/v1.1.0-alpha.1/SHA256SUMS` },
      ],
    },
    // ECHO-only 1.0.x stable release (does NOT include MINI or DAP Neo assets)
    {
      tag_name: stableTag,
      prerelease: false,
      draft: false,
      published_at: '2026-12-09T00:00:00Z',
      html_url: `${repoReleases}/tag/${stableTag}`,
      assets: [
        { name: 'ECHOECHO.img', browser_download_url: `${repoReleases}/download/${stableTag}/ECHOECHO.img` },
        { name: 'SHA256SUMS', browser_download_url: `${repoReleases}/download/${stableTag}/SHA256SUMS` },
      ],
    },
  ];

  const { window } = bootSite({
    href: `${siteOrigin}/install.html`,
    buildDom(body) {
      echoBadges = new FakeElement('div', { 'data-player-release-badges': 'echo' });
      mini512Badges = new FakeElement('div', { 'data-player-release-badges': 'echo-mini-512' });
      neoBadges = new FakeElement('div', { 'data-player-release-badges': 'fosi-neo' });

      echoBox = new FakeElement('article', { 'data-player-release-box': 'echo', 'data-release-mode': 'hydrate' });
      echoHeading = new FakeElement('h3', { 'data-release-heading': '' });
      echoDownload = new FakeElement('a', { 'data-release-download': '', href: `${repoReleases}/download/v1.0.0-rc.3/ECHOECHO.img` });
      echoBox.append(echoHeading, echoDownload);

      echoPreviewBox = new FakeElement('article', { 'data-player-preview-box': 'echo', hidden: true });
      mini512Box = new FakeElement('article', { 'data-player-release-box': 'echo-mini-512' });
      mini8gbBox = new FakeElement('article', { 'data-player-release-box': 'echo-mini-8gb' });
      mini8gbStockNotice = new FakeElement('p', { 'data-release-stock-notice': 'echo-mini-8gb' });
      neoBox = new FakeElement('article', { 'data-player-release-box': 'fosi-neo' });
      neoSummary = new FakeElement('p', { 'data-player-release-summary': 'fosi-neo' });
      body.append(echoBadges, mini512Badges, neoBadges, echoBox, echoPreviewBox, mini512Box, mini8gbBox, mini8gbStockNotice, neoBox, neoSummary);
    },
  });

  // The offline fallback shows ECHO Stable and the upcoming multi-player preview.
  const initialEcho = window[releasesApiName].get('echo');
  const initialNeo = window[releasesApiName].get('fosi-neo');
  assert.equal(initialEcho.primary.tag, stableTag);
  assert.equal(initialEcho.primary.sha256, 'a843c3ab2a52af86eb13537ccb3de23e085c8fda646545521654f2bcdaeb6b74');
  assert.equal(initialEcho.primary.channel, 'stable');
  assert.equal(initialEcho.primary.stockInstallAssetName, 'ECHOECHO.img');
  assert.equal(initialEcho.preview, null);
  assert.equal(initialNeo.status, 'upcoming');
  assert.equal(initialNeo.upcoming.targetVersion, '1.1.0-alpha');
  assert.equal(echoPreviewBox.hidden, false);
  assert.equal(echoPreviewBox.querySelector('.release-badge').textContent, 'Early Preview');
  assert.match(neoSummary.textContent, /Early Preview/);

  // Refresh from mocked GitHub Releases API
  await window[releasesApiName].refresh({
    force: true,
    fetch: async () => ({
      ok: true,
      json: async () => mockGitHubReleases,
    }),
  });

  // ECHO gets the 1.0.x stable release as primary AND v1.1.0-alpha.1 (Alpha) as preview (matching GNRECHO.IMG)
  const echoRel = window[releasesApiName].get('echo');
  assert.equal(echoRel.primary.tag, stableTag);
  assert.equal(echoRel.primary.channel, 'stable');
  assert.equal(echoRel.primary.assetName, 'ECHOECHO.img');
  assert.equal(echoRel.preview.tag, 'v1.1.0-alpha.1');
  assert.equal(echoRel.preview.channel, 'alpha');
  assert.equal(echoRel.preview.assetName, 'GNRECHO.IMG');
  assert.equal(echoHeading.textContent, brandName);
  assert.equal(echoDownload.getAttribute('href'), `${repoReleases}/download/${stableTag}/ECHOECHO.img`);
  assert.equal(echoPreviewBox.hidden, false);
  assert.equal(echoPreviewBox.querySelector('.release-badge').textContent, 'v1.1.0-alpha.1 Preview');
  assert.match(echoPreviewBox.collectText(), /Use GNRECHO\.IMG\. Check it against SHA256SUMS before copying/);
  assert.ok(echoBadges.collectText().includes(stableTag));
  assert.match(echoBadges.collectText(), /v1\.1\.0-alpha\.1/);

  // Eligibility is per board, even when one release contains every image.
  const mini512Rel = window[releasesApiName].get('echo-mini-512');
  assert.equal(mini512Rel.primary.tag, 'v1.1.0-alpha.1');
  assert.equal(mini512Rel.primary.channel, 'alpha');
  assert.equal(mini512Rel.primary.assetName, mini512Image);
  assert.equal(mini512Rel.primary.stockInstallAssetName, mini512StockImage);
  assert.equal(mini512Rel.preview, null);
  assert.match(mini512Badges.collectText(), /v1\.1\.0-alpha\.1/);
  assert.ok(mini512Box.collectText().includes(`First install (${mini512StockImage})`));

  const mini8gbRel = window[releasesApiName].get('echo-mini-8gb');
  assert.equal(mini8gbRel.primary.assetName, mini8gbImage);
  assert.equal(mini8gbRel.firstInstall.primary.assetName, mini8gbStockImage);
  assert.equal(mini8gbRel.preview, null);
  assert.equal(mini8gbBox.hidden, false);
  assert.ok(mini8gbBox.collectText().includes(`First install (${mini8gbStockImage})`));
  assert.ok(!mini8gbBox.collectText().includes(mini512StockImage));
  assert.equal(mini8gbStockNotice.hidden, false);
  assert.ok(mini8gbStockNotice.collectText().includes(mini8gbStockImage));
  assert.doesNotMatch(mini8gbStockNotice.collectText(), /ECHOECHO\.img/);

  const neoRel = window[releasesApiName].get('fosi-neo');
  assert.equal(neoRel.primary.tag, 'v1.1.0-alpha.1');
  assert.equal(neoRel.primary.channel, 'alpha');
  assert.equal(neoRel.primary.assetName, neoImage);
  assert.equal(neoRel.primary.stockInstallAssetName, neoStockImage);
  assert.equal(neoRel.firstInstall.primary.assetName, neoStockImage);
  assert.equal(neoRel.primary.checksumUrl, `${repoReleases}/download/v1.1.0-alpha.1/SHA256SUMS`);
  assert.match(neoBadges.collectText(), /v1\.1\.0-alpha\.1/);
  assert.ok(neoBox.collectText().includes(`First install (${neoStockImage})`));
  assert.ok(neoBox.collectText().includes(neoImage));
  assert.equal(neoSummary.textContent, 'v1.1.0-alpha.1 Preview');
});

test('pinned and cached alpha releases pair first installs with the matching update only', () => {
  const config = runInNewContext(`${configSource}; ${configGlobalName};`, {});
  const tag = 'v1.1.0-alpha.1';
  config.targets['echo-mini-8gb'].releases.stable = { tag: 'v1.1.0', assetName: mini8gbImage };
  config.targets['echo-mini-8gb'].releases.prerelease = { tag, assetName: mini8gbImage, stockInstallAssetName: mini8gbStockImage };
  config.targets['fosi-neo'].releases.stable = { tag: 'v1.1.0', assetName: neoStockImage };
  config.targets['fosi-neo'].releases.prerelease = { tag, assetName: neoImage, stockInstallAssetName: neoStockImage };
  const releases = [{
    tag_name: tag, prerelease: true,
    assets: [
      mini8gbImage, mini8gbStockImage,
      { name: neoImage, browser_download_url: `${repoReleases}/download/${tag}/${neoStockImage}` },
      neoStockImage,
    ],
  }];
  const session = new Map([[`${brand}.githubReleases.v1`, JSON.stringify({ ts: Date.now(), releases })]]);
  for (const options of [{ customConfig: config }, { loadConfig: false, session }]) {
    const box = new FakeElement('article', { 'data-player-release-box': 'echo-mini-8gb' });
    box.append(new FakeElement('a', { href: mini8gbImage }));
    const preview = new FakeElement('article', { 'data-player-preview-box': 'echo-mini-8gb' });
    const pill = new FakeElement('span', { 'data-player-release-pill': 'echo-mini-8gb' });
    const neo = new FakeElement('article', { 'data-player-release-box': 'fosi-neo' });
    const stock = new FakeElement('p', { 'data-release-first-install-guide': 'fosi-neo' });
    stock.hidden = true;
    const { window } = bootSite({
      ...options,
      href: `${siteOrigin}/install.html#echo-mini-8gb`,
      buildDom(body) { body.append(box, preview, pill, neo, stock); },
    });
    const api = window[releasesApiName];
    assert.equal(api.matchTargetAssets('echo-mini-8gb', [mini8gbImage]), null);
    assert.equal(api.matchTargetAssets('fosi-neo', [neoStockImage]), null);
    assert.equal(api.get('echo-mini-8gb').primary.assetName, mini8gbImage);
    assert.equal(api.get('echo-mini-8gb').firstInstall.primary.assetName, mini8gbStockImage);
    assert.equal(box.hidden, false);
    assert.ok(box.collectText().includes(mini8gbStockImage));
    assert.equal(preview.hidden, true);
    assert.equal(pill.textContent, tag + ' Preview');
    assert.equal(api.get('fosi-neo').primary.assetName, neoImage);
    assert.equal(api.get('fosi-neo').firstInstall.primary.assetName, neoStockImage);
    assert.equal(stock.hidden, false);
    assert.ok(neo.collectText().includes(neoStockImage));
    assert.equal(api.get('fosi-neo').primary.downloadUrl, `${repoReleases}/download/${tag}/${neoImage}`);
    assert.ok(neo.querySelectorAll('a').some(a => a.getAttribute('href').includes(neoStockImage)));
  }
});

test('experimental first installs require a matching alpha pair on one tag', async () => {
  const guide = new FakeElement('div', { 'data-release-first-install-guide': 'echo-mini-8gb' });
  const { window } = bootSite({ buildDom(body) { body.append(guide); } });
  const api = window[releasesApiName];
  for (const tag of ['v1.1.0', 'v1.1.0-beta', 'v1.1.0-alphabet']) {
    await api.refresh({ releases: [{ tag_name: tag, assets: [mini8gbImage, mini8gbStockImage, neoImage, neoStockImage] }] });
    assert.equal(api.get('echo-mini-8gb').primary, null);
    assert.equal(api.get('fosi-neo').firstInstall.primary, null);
    assert.equal(guide.hidden, true);
  }
  await api.refresh({ releases: [
    { tag_name: 'v1.1.0-alpha.2', assets: [mini8gbImage, mini512StockImage, neoStockImage] },
    { tag_name: 'v1.1.0-alpha.1', assets: [mini512Image, mini8gbStockImage, neoImage] },
  ] });
  assert.equal(api.get('echo-mini-8gb').primary.assetName, mini8gbImage);
  assert.equal(api.get('echo-mini-8gb').firstInstall.primary, null);
  assert.equal(api.get('fosi-neo').firstInstall.primary, null);
  assert.equal(guide.hidden, true);
});

test('release discovery stops after finding every enabled image', async () => {
  const config = runInNewContext(`${configSource}; ${configGlobalName};`, {});
  config.githubApiReleasesUrl = config.githubApiReleasesUrl.replace('per_page=100', 'per_page=1');
  config.targets['echo-mini-8gb'].releases.stable = { tag: 'v1.1.0', assetName: mini8gbImage };
  config.targets['fosi-neo'].releases.stable = { tag: 'v1.1.0', assetName: null, stockInstallAssetName: neoStockImage };
  const { window } = bootSite({ customConfig: config, buildDom() {} });
  const calls = [];
  await window[releasesApiName].refresh({
    force: true,
    fetch: async url => {
      calls.push(url);
      return { ok: true, json: async () => [{
        tag_name: 'v1.1.1-alpha.1',
        assets: ['ECHOECHO.img', mini512Image, mini512StockImage, mini8gbImage, mini8gbStockImage, neoImage, neoStockImage].map(name => ({ name })),
      }] };
    },
  });
  assert.deepEqual(calls, [config.githubApiReleasesUrl]);
});

test('untrusted external download URLs from GitHub API responses are rejected and replaced with canonical GitHub URLs', async () => {
  const { window } = bootSite({
    href: `${siteOrigin}/install.html`,
    buildDom() {},
  });

  await window[releasesApiName].refresh({
    releases: [
      {
        tag_name: 'v1.1.0-alpha.1',
        prerelease: true,
        draft: false,
        html_url: 'https://evil.example/tag/v1.1.0-alpha.1',
        assets: [
          { name: neoImage, browser_download_url: `https://evil.example/${neoImage}` },
          { name: 'SHA256SUMS', browser_download_url: 'javascript:alert(1)' },
        ],
      },
    ],
  });

  const neoRel = window[releasesApiName].get('fosi-neo');
  assert.equal(neoRel.primary.releaseUrl, `${repoReleases}/tag/v1.1.0-alpha.1`);
  assert.equal(neoRel.primary.downloadUrl, `${repoReleases}/download/v1.1.0-alpha.1/${neoImage}`);
  assert.equal(neoRel.primary.checksumUrl, `${repoReleases}/download/v1.1.0-alpha.1/SHA256SUMS`);
});

test('adding a 4th player in players-config.js works without modifying site.js', () => {
  const baseConfig = runInNewContext(`${configSource}; ${configGlobalName};`, {});
  const extended = structuredClone(baseConfig);
  extended.players.push({
    id: 'echo-nano',
    slug: 'echo-nano',
    name: 'Snowsky ECHO Nano',
    shortName: 'ECHO Nano',
    aliases: ['echo-nano', 'nano'],
    defaultTarget: 'echo-nano',
    targets: ['echo-nano'],
    screen: { width: 128, height: 64, label: '128 × 64' },
    routes: { install: 'install.html#echo-nano', docs: 'docs.html?player=echo-nano' },
  });
  extended.targets['echo-nano'] = {
    id: 'echo-nano',
    player: 'echo-nano',
    name: 'Snowsky ECHO Nano',
    shortName: 'ECHO Nano',
    primaryAsset: 'GNRNANO.IMG',
    checksumFile: 'SHA256SUMS',
    assetPatterns: ['^GNRNANO\\.IMG$'],
    releases: {
      stable: null,
      prerelease: { tag: 'v1.1.0-alpha.1', channel: 'alpha', assetName: 'GNRNANO.IMG' },
    },
  };

  let switcher;
  let nanoOnly;
  let routeLink;
  const { window } = bootSite({
    href: `${siteOrigin}/players.html?player=nano`,
    customConfig: extended,
    buildDom(body) {
      switcher = new FakeElement('div', { 'data-player-switcher': 'auto' });
      nanoOnly = new FakeElement('div', { 'data-player-only': 'echo-nano' });
      routeLink = new FakeElement('a', { href: 'install.html', 'data-player-route': 'install' });
      body.append(switcher, nanoOnly, routeLink);
    },
  });

  assert.equal(switcher.querySelectorAll('[data-player-choice]').length, 4);
  assert.equal(window[playerApiName].get(), 'echo-nano');
  assert.equal(nanoOnly.hidden, false);
  assert.equal(routeLink.getAttribute('href'), 'install.html#echo-nano');
  assert.equal(window[releasesApiName].get('echo-nano').primary.tag, 'v1.1.0-alpha.1');
});

test('release resolver is feed-order independent for [v1.2.0-beta.1, v1.1.0] vs [v1.1.0, v1.2.0-beta.1]', () => {
  const { window } = bootSite({
    href: `${siteOrigin}/install.html`,
    buildDom() {},
  });

  const betaRelease = {
    tag_name: 'v1.2.0-beta.1',
    prerelease: true,
    draft: false,
    html_url: `${repoReleases}/tag/v1.2.0-beta.1`,
    assets: [
      { name: 'ECHOECHO.img', browser_download_url: `${repoReleases}/download/v1.2.0-beta.1/ECHOECHO.img` },
      { name: neoImage, browser_download_url: `${repoReleases}/download/v1.2.0-beta.1/${neoImage}` },
      { name: 'SHA256SUMS', browser_download_url: `${repoReleases}/download/v1.2.0-beta.1/SHA256SUMS` },
    ],
  };
  const stableRelease = {
    tag_name: 'v1.1.0',
    prerelease: false,
    draft: false,
    html_url: `${repoReleases}/tag/v1.1.0`,
    assets: [
      { name: 'ECHOECHO.img', browser_download_url: `${repoReleases}/download/v1.1.0/ECHOECHO.img` },
      { name: neoImage, browser_download_url: `${repoReleases}/download/v1.1.0/${neoImage}` },
      { name: 'SHA256SUMS', browser_download_url: `${repoReleases}/download/v1.1.0/SHA256SUMS` },
    ],
  };

  for (const targetId of ['echo', 'fosi-neo']) {
    const betaFirst = window[releasesApiName].resolveTarget(targetId, [betaRelease, stableRelease]);
    const stableFirst = window[releasesApiName].resolveTarget(targetId, [stableRelease, betaRelease]);
    assert.deepEqual(betaFirst, stableFirst, `order mismatch for ${targetId}`);
    assert.equal(betaFirst.primary.tag, 'v1.1.0');
    assert.equal(betaFirst.primary.channel, 'stable');
    assert.equal(betaFirst.preview.tag, 'v1.2.0-beta.1');
    assert.equal(betaFirst.preview.channel, 'beta');
    assert.equal(betaFirst.latest.tag, 'v1.2.0-beta.1');
  }
});

test('ECHO hydrate card updates link, checksum visibility, button label, copy, update steps, and verify command atomically', async () => {
  let badge;
  let heading;
  let copy;
  let downloadLink;
  let checksumLink;
  let notesLink;
  let stockNotice;
  let updateAsset;
  let appleDouble;
  let verifyCommand;
  let verifyCmdSpan;

  const { window } = bootSite({
    href: `${siteOrigin}/install.html`,
    buildDom(body) {
      const box = new FakeElement('article', { 'data-player-release-box': 'echo', 'data-release-mode': 'hydrate' });
      badge = new FakeElement('span', { class: 'release-badge release-badge--rc', 'data-release-badge-slot': '' });
      heading = new FakeElement('h3', { 'data-release-heading': '' });
      copy = new FakeElement('p', { 'data-release-copy': '' });
      copy.textContent = 'Use ECHOECHO.img for a first install from FiiO firmware. Check against SHA256SUMS.';
      downloadLink = new FakeElement('a', {
        'data-release-download': '',
        href: `${repoReleases}/download/v1.0.0-rc.3/ECHOECHO.img`,
      });
      checksumLink = new FakeElement('a', {
        'data-release-checksum': '',
        href: `${repoReleases}/download/v1.0.0-rc.3/SHA256SUMS`,
      });
      notesLink = new FakeElement('a', {
        'data-release-notes': '',
        href: `${repoReleases}/tag/v1.0.0-rc.3`,
      });
      box.append(badge, heading, copy, downloadLink, checksumLink, notesLink);

      stockNotice = new FakeElement('p', { class: 'callout', 'data-release-stock-notice': 'echo', hidden: true });
      updateAsset = new FakeElement('code', { 'data-release-update-asset': 'echo' });
      updateAsset.textContent = 'ECHOECHO.img';
      appleDouble = new FakeElement('code', { 'data-release-update-asset': 'echo', 'data-asset-prefix': '._' });
      appleDouble.textContent = '._ECHOECHO.img';
      verifyCommand = new FakeElement('code', { id: 'verify-command', 'data-release-verify-command': 'echo' });
      verifyCmdSpan = new FakeElement('span', { class: 'cmd' });
      verifyCmdSpan.textContent = 'shasum -a 256 "/Volumes/YOUR_ECHO/ECHOECHO.img"';
      verifyCommand.append(verifyCmdSpan);

      body.append(box, stockNotice, updateAsset, appleDouble, verifyCommand);
    },
  });

  // Scenario 1: Release has GNRECHO.IMG only (no ECHOECHO.img stock-install image) AND no SHA256SUMS
  await window[releasesApiName].refresh({
    releases: [
      {
        tag_name: 'v1.1.0',
        prerelease: false,
        draft: false,
        html_url: `${repoReleases}/tag/v1.1.0`,
        assets: [
          { name: 'GNRECHO.IMG', browser_download_url: `${repoReleases}/download/v1.1.0/GNRECHO.IMG` },
        ],
      },
    ],
  });

  assert.equal(heading.textContent, brandName);
  assert.equal(downloadLink.getAttribute('href'), `${repoReleases}/download/v1.1.0/GNRECHO.IMG`);
  assert.match(downloadLink.collectText(), /GNRECHO\.IMG/);
  assert.match(downloadLink.collectText(), /update only/i);
  assert.doesNotMatch(downloadLink.collectText(), /ECHOECHO\.img/i);
  assert.equal(checksumLink.hidden, true);
  assert.equal(checksumLink.getAttribute('href'), null);
  assert.equal(notesLink.getAttribute('href'), `${repoReleases}/tag/v1.1.0`);
  assert.match(copy.collectText(), /GNRECHO\.IMG/);
  assert.match(copy.collectText(), new RegExp(`GNRECHO\\.IMG\\s+updates a player already running ${brandName}`));
  assert.match(copy.collectText(), /For a first install, use a release with\s+ECHOECHO\.img/);
  assert.doesNotMatch(copy.collectText(), /Use ECHOECHO\.img/i);
  assert.doesNotMatch(copy.collectText(), /SHA256SUMS/i);
  assert.equal(stockNotice.hidden, false);
  assert.match(stockNotice.collectText(), /ECHOECHO\.img/);
  assert.match(stockNotice.collectText(), /GNRECHO\.IMG/);
  assert.equal(updateAsset.textContent, 'GNRECHO.IMG');
  assert.equal(appleDouble.textContent, '._GNRECHO.IMG');
  assert.equal(verifyCmdSpan.textContent, 'shasum -a 256 "/Volumes/YOUR_ECHO/GNRECHO.IMG"');

  // Scenario 2: Subsequent release with both ECHOECHO.img and SHA256SUMS restores checksum link, copy, and update hooks
  await window[releasesApiName].refresh({
    releases: [
      {
        tag_name: 'v1.1.1',
        prerelease: false,
        draft: false,
        html_url: `${repoReleases}/tag/v1.1.1`,
        assets: [
          { name: 'ECHOECHO.img', browser_download_url: `${repoReleases}/download/v1.1.1/ECHOECHO.img` },
          { name: 'SHA256SUMS', browser_download_url: `${repoReleases}/download/v1.1.1/SHA256SUMS` },
        ],
      },
    ],
  });

  assert.equal(downloadLink.getAttribute('href'), `${repoReleases}/download/v1.1.1/ECHOECHO.img`);
  assert.match(downloadLink.collectText(), /ECHOECHO\.img/);
  assert.equal(checksumLink.hidden, false);
  assert.equal(checksumLink.getAttribute('href'), `${repoReleases}/download/v1.1.1/SHA256SUMS`);
  assert.match(copy.collectText(), /ECHOECHO\.img/);
  assert.match(copy.collectText(), /SHA256SUMS/);
  assert.equal(stockNotice.hidden, true);
  assert.equal(updateAsset.textContent, 'ECHOECHO.img');
  assert.equal(appleDouble.textContent, '._ECHOECHO.img');
  assert.equal(verifyCmdSpan.textContent, 'shasum -a 256 "/Volumes/YOUR_ECHO/ECHOECHO.img"');
});

test('install.html?player=echo#fosi-neo keeps model guide, switcher, picker, and storage in agreement', () => {
  const storage = new Map();
  let btns;
  let links;
  let guides;

  const { window, document } = bootSite({
    href: `${siteOrigin}/install.html?player=echo#fosi-neo`,
    storage,
    buildDom(body) {
      const switcher = new FakeElement('div', { 'data-player-switcher': '' });
      btns = ['echo', 'echo-mini', 'fosi-neo'].map((p) => {
        const b = new FakeElement('button', { type: 'button', 'data-player-choice': p });
        switcher.append(b);
        return b;
      });
      const picker = new FakeElement('nav', { class: 'player-picker' });
      links = ['echo', 'echo-mini-512', 'echo-mini-8gb', 'fosi-neo'].map((id) => {
        const a = new FakeElement('a', { href: `#${id}` });
        picker.append(a);
        return a;
      });
      guides = ['echo', 'echo-mini-512', 'echo-mini-8gb', 'fosi-neo'].map((id) =>
        new FakeElement('section', { class: 'model-guide', id }),
      );
      body.append(switcher, picker, ...guides);
    },
  });

  // Explicit #fosi-neo model-guide hash wins consistently across every UI element and persisted state
  assert.equal(window[playerApiName].get(), 'fosi-neo');
  assert.equal(window[playerApiName].getTarget(), 'fosi-neo');
  assert.equal(document.documentElement.dataset.selectedPlayer, 'fosi-neo');
  assert.equal(document.documentElement.dataset.selectedTarget, 'fosi-neo');
  assert.equal(storage.get(playerStorageKey), 'fosi-neo');
  assert.equal(storage.get(targetStorageKey), 'fosi-neo');
  assert.equal(btns[0].getAttribute('aria-pressed'), 'false');
  assert.equal(btns[2].getAttribute('aria-pressed'), 'true');
  assert.equal(guides[0].classList.contains('is-active'), false);
  assert.equal(guides[3].classList.contains('is-active'), true);
  assert.equal(guides.filter((g) => g.classList.contains('is-active')).length, 1);
  assert.equal(links[0].getAttribute('aria-current'), null);
  assert.equal(links[3].getAttribute('aria-current'), 'page');

  // Switching to ECHO via the switcher updates the active model guide instead of leaving two guides visible
  btns[0].click();
  assert.equal(window[playerApiName].get(), 'echo');
  assert.equal(window[playerApiName].getTarget(), 'echo');
  assert.equal(document.documentElement.dataset.selectedPlayer, 'echo');
  assert.equal(guides[0].classList.contains('is-active'), true);
  assert.equal(guides[3].classList.contains('is-active'), false);
  assert.equal(guides.filter((g) => g.classList.contains('is-active')).length, 1);
  assert.equal(links[0].getAttribute('aria-current'), 'page');
  assert.equal(links[3].getAttribute('aria-current'), null);
});

function bootInstallSteps(href, { storage = new Map(), defaultPlayer, choices = [] } = {}) {
  const guides = {};
  // Like install.html, ECHO's step ids are generic and the other targets prefix theirs. Some targets
  // lack a step or hide it here, to reach the fallbacks.
  const steps = {
    echo: [['get'], ['first-install', ['from-custom-firmware']], ['setup'], ['update', ['usb']], ['return-to-stock'], ['recovery']],
    'echo-mini-512': [['echo-mini-512-first-install'], ['echo-mini-512-update']],
    'echo-mini-8gb': [['echo-mini-8gb-return-to-stock'], ['echo-mini-8gb-first-install', [], true], ['echo-mini-8gb-update']],
    'fosi-neo': [['fosi-neo-first-install', [], true], ['fosi-neo-update'], ['fosi-neo-return-to-stock']],
  };
  const site = bootSite({
    href,
    storage,
    buildDom(body) {
      if (defaultPlayer) body.setAttribute('data-default-player', defaultPlayer);
      const picker = new FakeElement('nav', { class: 'player-picker' });
      for (const id of Object.keys(steps)) picker.append(new FakeElement('a', { href: `#${id}` }));
      body.append(picker);
      // The MINI route's storage-edition choices, outside every guide (site_install.route_steps).
      for (const [id, names] of choices) body.append(new FakeElement('p', { class: 'step-choice', id, 'data-step-choice': names }));
      for (const [id, children] of Object.entries(steps)) {
        const guide = new FakeElement('section', { class: 'model-guide', id });
        for (const [stepId, nested = [], hidden = false] of children) {
          const step = new FakeElement('section', hidden ? { id: stepId, hidden: true } : { id: stepId });
          for (const nestedId of nested) step.append(new FakeElement('p', { id: nestedId }));
          guide.append(step);
        }
        guides[id] = guide;
        body.append(guide);
      }
    },
  });
  const active = () => Object.keys(guides).filter((id) => guides[id].classList.contains('is-active'));
  return { ...site, active };
}

{
  const cases = [
    { href: `${siteOrigin}/echo-mini/install.html#update`, defaultPlayer: 'echo-mini',
      target: 'echo-mini-512', hash: '#echo-mini-512-update', saved: ['echo-mini', 'echo-mini-512'] },
    { href: `${siteOrigin}/install.html?player=echo-mini#update`,
      target: 'echo-mini-512', hash: '#echo-mini-512-update', saved: ['echo-mini', 'echo-mini-512'] },
    { href: `${siteOrigin}/fosi-dap-neo/install.html#update`, defaultPlayer: 'fosi-neo',
      target: 'fosi-neo', hash: '#fosi-neo-update', saved: ['fosi-neo', 'fosi-neo'] },
    { href: `${siteOrigin}/install.html#update`, stored: ['echo-mini', 'echo-mini-512'],
      target: 'echo-mini-512', hash: '#echo-mini-512-update', saved: ['echo-mini', 'echo-mini-512'] },
    { href: `${siteOrigin}/install.html#update`, stored: ['echo-mini', 'echo-mini-8gb'],
      target: 'echo-mini-8gb', hash: '#echo-mini-8gb-update', saved: ['echo-mini', 'echo-mini-8gb'] },
    { href: `${siteOrigin}/install.html#return-to-stock`, stored: ['echo-mini', 'echo-mini-8gb'],
      target: 'echo-mini-8gb', hash: '#echo-mini-8gb-return-to-stock', saved: ['echo-mini', 'echo-mini-8gb'] },
    // A step nested in ECHO's update section lands on the target's own update steps.
    { href: `${siteOrigin}/fosi-dap-neo/install.html#usb`, defaultPlayer: 'fosi-neo',
      target: 'fosi-neo', hash: '#fosi-neo-update', saved: ['fosi-neo', 'fosi-neo'] },
    // No equivalent step, or one hidden until a release provides it: the target's own section top.
    { href: `${siteOrigin}/fosi-dap-neo/install.html#setup`, defaultPlayer: 'fosi-neo',
      target: 'fosi-neo', hash: '#fosi-neo', saved: ['fosi-neo', 'fosi-neo'] },
    { href: `${siteOrigin}/install.html?player=echo-mini-8gb#first-install`,
      target: 'echo-mini-8gb', hash: '#echo-mini-8gb', saved: ['echo-mini', 'echo-mini-8gb'] },
    { href: `${siteOrigin}/install.html?player=fosi-neo#first-install`,
      target: 'fosi-neo', hash: '#fosi-neo', saved: ['fosi-neo', 'fosi-neo'] },
  ];
  for (const { href, defaultPlayer, stored, target, hash, saved } of cases) {
    const context = stored ? ` with ${stored[1]} saved` : '';
    test(`install step anchor ${href.slice(siteOrigin.length)}${context} opens ${hash} without switching to ECHO`, () => {
      const storage = new Map(stored ? [[playerStorageKey, stored[0]], [targetStorageKey, stored[1]]] : []);
      const { window, env, active } = bootInstallSteps(href, { storage, defaultPlayer });
      assert.equal(window[playerApiName].getTarget(), target);
      assert.deepEqual(active(), [target]);
      assert.equal(env.location.hash, hash);
      assert.deepEqual([storage.get(playerStorageKey), storage.get(targetStorageKey)], saved);
    });
  }
}

for (const [stored, hash] of [[null, '#echo-mini-512-update'], ['echo-mini-8gb', '#echo-mini-8gb-update']]) {
  test(`on the MINI route a generic step skips the storage choice for ${stored || 'the default edition'}`, () => {
    const storage = new Map(stored ? [[playerStorageKey, 'echo-mini'], [targetStorageKey, stored]] : []);
    const { window, env, active } = bootInstallSteps(`${siteOrigin}/echo-mini/install.html#usb`, {
      storage, defaultPlayer: 'echo-mini', choices: [['usb', 'usb update'], ['update', 'update']],
    });
    assert.equal(env.location.hash, hash);
    assert.deepEqual(active(), [window[playerApiName].getTarget()]);
    assert.equal(window[playerApiName].get(), 'echo-mini');
  });
}

test('with no player context an old ECHO install link still opens ECHO without saving a player', () => {
  const storage = new Map();
  const { window, env, active, changeHash } = bootInstallSteps(`${siteOrigin}/install.html#return-to-stock`, { storage });
  assert.equal(window[playerApiName].get(), 'echo');
  assert.deepEqual(active(), ['echo']);
  assert.equal(env.location.hash, '#return-to-stock');
  assert.equal(storage.size, 0);

  // A target-specific step names its player, as the model-guide anchor itself does.
  changeHash('#fosi-neo-return-to-stock');
  assert.equal(window[playerApiName].getTarget(), 'fosi-neo');
  assert.deepEqual(active(), ['fosi-neo']);
  assert.equal(env.location.hash, '#fosi-neo-return-to-stock');
});

test('changing to a generic step anchor keeps the visitor on their own guide', () => {
  const storage = new Map([[playerStorageKey, 'fosi-neo'], [targetStorageKey, 'fosi-neo']]);
  const { window, env, active, changeHash } = bootInstallSteps(`${siteOrigin}/install.html`, { storage });
  assert.deepEqual(active(), ['fosi-neo']);
  changeHash('#update');
  assert.equal(window[playerApiName].getTarget(), 'fosi-neo');
  assert.deepEqual(active(), ['fosi-neo']);
  assert.equal(env.location.hash, '#fosi-neo-update');
  assert.equal(storage.get(playerStorageKey), 'fosi-neo');
  assert.equal(storage.get(targetStorageKey), 'fosi-neo');
});

test('per-target aliases resolve 8 GB and stock-install aliases to the exact target', () => {
  let onlyMini512;
  let onlyMini8gb;
  let routeInstall;

  const { window } = bootSite({
    href: `${siteOrigin}/players.html?player=${mini8gbAlias}`,
    buildDom(body) {
      onlyMini512 = new FakeElement('div', { 'data-player-only': 'echo-mini-512' });
      onlyMini8gb = new FakeElement('div', { 'data-player-only': 'echo-mini-8gb' });
      routeInstall = new FakeElement('a', { href: 'install.html', 'data-player-route': 'install' });
      body.append(onlyMini512, onlyMini8gb, routeInstall);
    },
  });

  assert.equal(window[playerApiName].get(), 'echo-mini');
  assert.equal(window[playerApiName].getTarget(), 'echo-mini-8gb');
  assert.equal(window[playerApiName].normalize(mini8gbAlias), 'echo-mini');
  assert.equal(window[playerApiName].normalizeTarget(mini8gbAlias), 'echo-mini-8gb');
  assert.equal(window[playerApiName].normalizeTarget(mini512Alias), 'echo-mini-512');
  assert.equal(window[playerApiName].normalizeTarget(mini512StockAlias), 'echo-mini-512');
  assert.equal(window[playerApiName].normalizeTarget(neoStockAlias), 'fosi-neo');
  assert.equal(onlyMini512.hidden, true);
  assert.equal(onlyMini8gb.hidden, false);
  assert.equal(routeInstall.getAttribute('href'), 'install.html#echo-mini-8gb');
});

test('per-asset checksums are scoped accurately and never claimed to verify a separate stock-install image', async () => {
  let mini512Box;
  let mini512PreviewBox;

  const { window } = bootSite({
    href: `${siteOrigin}/install.html`,
    buildDom(body) {
      mini512Box = new FakeElement('article', { 'data-player-release-box': 'echo-mini-512' });
      mini512PreviewBox = new FakeElement('article', { 'data-player-preview-box': 'echo-mini-512', hidden: true });
      body.append(mini512Box, mini512PreviewBox);
    },
  });

  // Primary + preview releases with BOTH update & stock-install images, but ONLY primary .sha256
  await window[releasesApiName].refresh({
    releases: [
      {
        tag_name: 'v1.1.0',
        prerelease: false,
        draft: false,
        html_url: `${repoReleases}/tag/v1.1.0`,
        assets: [
          { name: mini512Image, browser_download_url: `${repoReleases}/download/v1.1.0/${mini512Image}` },
          { name: mini512StockImage, browser_download_url: `${repoReleases}/download/v1.1.0/${mini512StockImage}` },
          { name: `${mini512Image}.sha256`, browser_download_url: `${repoReleases}/download/v1.1.0/${mini512Image}.sha256` },
        ],
      },
      {
        tag_name: 'v1.2.0-beta.1',
        prerelease: true,
        draft: false,
        html_url: `${repoReleases}/tag/v1.2.0-beta.1`,
        assets: [
          { name: mini512Image, browser_download_url: `${repoReleases}/download/v1.2.0-beta.1/${mini512Image}` },
          { name: mini512StockImage, browser_download_url: `${repoReleases}/download/v1.2.0-beta.1/${mini512StockImage}` },
          { name: `${mini512Image}.sha256`, browser_download_url: `${repoReleases}/download/v1.2.0-beta.1/${mini512Image}.sha256` },
        ],
      },
    ],
  });

  const rel = window[releasesApiName].get('echo-mini-512');
  assert.equal(rel.primary.checksumName, `${mini512Image}.sha256`);
  assert.equal(rel.primary.checksumShared, false);
  assert.equal(rel.primary.stockChecksumName, null);
  assert.equal(rel.primary.stockChecksumUrl, null);
  assert.equal(rel.preview.checksumName, `${mini512Image}.sha256`);
  assert.equal(rel.preview.checksumShared, false);
  assert.equal(rel.preview.stockChecksumName, null);
  assert.equal(rel.preview.stockChecksumUrl, null);

  const primaryText = mini512Box.collectText();
  assert.ok(primaryText.includes(`${mini512Image}.sha256 verifies ${mini512Image} only`));
  assert.ok(primaryText.includes(`no checksum file is published for ${mini512StockImage}`));
  assert.ok(primaryText.includes(`${mini512Image}.sha256 (${mini512Image} only) ↓`));

  const previewText = mini512PreviewBox.collectText();
  assert.ok(previewText.includes(`${mini512Image}.sha256 verifies ${mini512Image} only`));
  assert.ok(previewText.includes(`no checksum file is published for ${mini512StockImage}`));
  assert.ok(previewText.includes(`${mini512Image}.sha256 (${mini512Image} only) ↓`));

  // Shared SHA256SUMS.txt covers both primary and stock-install images
  await window[releasesApiName].refresh({
    releases: [
      {
        tag_name: 'v1.1.1',
        prerelease: false,
        draft: false,
        html_url: `${repoReleases}/tag/v1.1.1`,
        assets: [
          { name: mini512Image, browser_download_url: `${repoReleases}/download/v1.1.1/${mini512Image}` },
          { name: mini512StockImage, browser_download_url: `${repoReleases}/download/v1.1.1/${mini512StockImage}` },
          { name: 'SHA256SUMS.txt', browser_download_url: `${repoReleases}/download/v1.1.1/SHA256SUMS.txt` },
        ],
      },
    ],
  });

  const sharedRel = window[releasesApiName].get('echo-mini-512');
  assert.equal(sharedRel.primary.checksumName, 'SHA256SUMS.txt');
  assert.equal(sharedRel.primary.checksumShared, true);
  assert.equal(sharedRel.primary.stockChecksumName, 'SHA256SUMS.txt');
  assert.equal(sharedRel.primary.stockChecksumUrl, `${repoReleases}/download/v1.1.1/SHA256SUMS.txt`);
  assert.ok(mini512Box.collectText().includes('Check your file against SHA256SUMS.txt'));
  assert.ok(mini512Box.collectText().includes(`Update (${mini512Image})`));

  // Distinct per-file checksums for both stock-install and update images are tracked separately
  await window[releasesApiName].refresh({
    releases: [
      {
        tag_name: 'v1.1.2',
        prerelease: false,
        draft: false,
        html_url: `${repoReleases}/tag/v1.1.2`,
        assets: [
          { name: mini512Image, browser_download_url: `${repoReleases}/download/v1.1.2/${mini512Image}` },
          { name: mini512StockImage, browser_download_url: `${repoReleases}/download/v1.1.2/${mini512StockImage}` },
          { name: `${mini512Image}.sha256`, browser_download_url: `${repoReleases}/download/v1.1.2/${mini512Image}.sha256` },
          { name: `${mini512StockImage}.sha256`, browser_download_url: `${repoReleases}/download/v1.1.2/${mini512StockImage}.sha256` },
        ],
      },
    ],
  });

  const bothPerFile = window[releasesApiName].get('echo-mini-512');
  assert.equal(bothPerFile.primary.checksumShared, false);
  assert.equal(bothPerFile.primary.checksumName, `${mini512Image}.sha256`);
  assert.equal(bothPerFile.primary.stockChecksumName, `${mini512StockImage}.sha256`);
  assert.equal(bothPerFile.primary.stockChecksumUrl, `${repoReleases}/download/v1.1.2/${mini512StockImage}.sha256`);
  assert.ok(mini512Box.collectText().includes(`${mini512StockImage}.sha256`));
  assert.ok(mini512Box.collectText().includes(`${mini512Image}.sha256`));
});

test('parseVersionTag rejects noncanonical leading-zero numeric identifiers and tie-breaks are feed-order independent', () => {
  const { window } = bootSite({
    href: `${siteOrigin}/install.html`,
    buildDom() {},
  });

  const api = window[releasesApiName];
  assert.equal(api.parseVersionTag('v1.2.0-rc.01'), null);
  assert.equal(api.parseVersionTag('v01.2.0'), null);
  assert.equal(api.parseVersionTag('v1.2.0-rc..1'), null);
  assert.equal(api.parseVersionTag('v1.2.0-rc.1.'), null);
  assert.ok(api.parseVersionTag('v1.2.0-rc.0'));
  assert.ok(api.parseVersionTag('v1.2.0-rc.1'));

  const noncanonical = {
    tag_name: 'v1.2.0-rc.01',
    prerelease: true,
    draft: false,
    html_url: `${repoReleases}/tag/v1.2.0-rc.01`,
    assets: [{ name: 'ECHOECHO.img', browser_download_url: `${repoReleases}/download/v1.2.0-rc.01/ECHOECHO.img` }],
  };
  const canonical = {
    tag_name: 'v1.2.0-rc.1',
    prerelease: true,
    draft: false,
    published_at: '2026-12-10T01:00:00Z',
    html_url: `${repoReleases}/tag/v1.2.0-rc.1`,
    assets: [{ name: 'ECHOECHO.img', browser_download_url: `${repoReleases}/download/v1.2.0-rc.1/ECHOECHO.img` }],
  };
  const duplicateOlder = {
    tag_name: 'v1.2.0-rc.1',
    prerelease: true,
    draft: false,
    published_at: '2026-12-09T01:00:00Z',
    html_url: `${repoReleases}/tag/v1.2.0-rc.1`,
    assets: [{ name: 'GNRECHO.IMG', browser_download_url: `${repoReleases}/download/v1.2.0-rc.1/GNRECHO.IMG` }],
  };

  const orderA = api.resolveTarget('echo', [noncanonical, canonical, duplicateOlder]);
  const orderB = api.resolveTarget('echo', [duplicateOlder, noncanonical, canonical]);
  assert.deepEqual(orderA, orderB);
  assert.equal(orderA.primary.tag, 'v1.2.0-rc.1');
  assert.equal(orderA.primary.assetName, 'ECHOECHO.img');
  assert.equal(orderA.primary.parsed.major, 1);
  assert.equal(orderA.primary.parsed.minor, 2);
  assert.equal(orderA.primary.parsed.patch, 0);
});

test('unchanged release refresh skips rebuilding release DOM nodes to preserve focus', async () => {
  let echoBadges;
  let echoBox;
  let neoBox;

  const { window } = bootSite({
    href: `${siteOrigin}/install.html`,
    buildDom(body) {
      echoBadges = new FakeElement('div', { 'data-player-release-badges': 'echo' });
      echoBox = new FakeElement('article', { 'data-player-release-box': 'echo' });
      neoBox = new FakeElement('article', { 'data-player-release-box': 'fosi-neo' });
      body.append(echoBadges, echoBox, neoBox);
    },
  });

  const echoRelease = {
    tag_name: 'v1.0.0',
    prerelease: false,
    draft: false,
    html_url: `${repoReleases}/tag/v1.0.0`,
    assets: [
      { name: 'ECHOECHO.img', browser_download_url: `${repoReleases}/download/v1.0.0/ECHOECHO.img` },
      { name: 'SHA256SUMS', browser_download_url: `${repoReleases}/download/v1.0.0/SHA256SUMS` },
    ],
  };
  const neoRelease = {
    tag_name: 'v1.1.0-alpha.1',
    prerelease: true,
    draft: false,
    html_url: `${repoReleases}/tag/v1.1.0-alpha.1`,
    assets: [
      { name: neoImage, browser_download_url: `${repoReleases}/download/v1.1.0-alpha.1/${neoImage}` },
      { name: 'SHA256SUMS', browser_download_url: `${repoReleases}/download/v1.1.0-alpha.1/SHA256SUMS` },
    ],
  };

  await window[releasesApiName].refresh({ releases: [echoRelease] });
  const echoBadgeChild = echoBadges.children[0];
  const echoBoxChild = echoBox.children[0];
  const neoBoxChildBefore = neoBox.children[0];

  // Identical refresh keeps exact DOM node references intact
  await window[releasesApiName].refresh({ releases: [echoRelease] });
  assert.strictEqual(echoBadges.children[0], echoBadgeChild);
  assert.strictEqual(echoBox.children[0], echoBoxChild);
  assert.strictEqual(neoBox.children[0], neoBoxChildBefore);

  // Refresh that changes only fosi-neo leaves echo DOM intact while updating fosi-neo
  await window[releasesApiName].refresh({ releases: [echoRelease, neoRelease] });
  assert.strictEqual(echoBadges.children[0], echoBadgeChild);
  assert.strictEqual(echoBox.children[0], echoBoxChild);
  assert.notStrictEqual(neoBox.children[0], neoBoxChildBefore);
  assert.ok(neoBox.collectText().includes('v1.1.0-alpha.1'));
});

test('localized homepage (/es/index.html and /es/) keeps hydrated Install and Docs links root-relative', () => {
  for (const pageHref of [`${siteOrigin}/es/index.html`, `${siteOrigin}/es/`]) {
    let heroInstall;
    let bottomInstall;
    let docsLink;
    let legacyHrefLink;
    let btns;

    bootSite({
      href: pageHref,
      storage: new Map([[playerStorageKey, 'echo-mini'], [targetStorageKey, 'echo-mini-8gb']]),
      buildDom(body) {
        const switcher = new FakeElement('div', { 'data-player-switcher': '', 'data-player-no-url': '' });
        btns = ['echo', 'echo-mini', 'fosi-neo'].map((p) => {
          const b = new FakeElement('button', { type: 'button', 'data-player-choice': p });
          switcher.append(b);
          return b;
        });
        heroInstall = new FakeElement('a', { href: '/install.html', 'data-player-route': 'install' });
        bottomInstall = new FakeElement('a', { href: '/install.html', 'data-player-route': 'install' });
        docsLink = new FakeElement('a', { href: '/docs.html', 'data-player-route': 'docs' });
        legacyHrefLink = new FakeElement('a', {
          href: '/install.html',
          'data-player-href-echo': 'install.html#echo',
          'data-player-href-echo-mini': 'install.html#echo-mini-512',
          'data-player-href-fosi-neo': 'install.html#fosi-neo',
        });
        body.append(switcher, heroInstall, bottomInstall, docsLink, legacyHrefLink);
      },
    });

    // Hydrated links on /es/ MUST resolve to /install.html and /docs.html, NEVER /es/install.html
    assert.equal(heroInstall.getAttribute('href'), '/install.html#echo-mini-8gb');
    assert.equal(new URL(heroInstall.getAttribute('href'), pageHref).pathname, '/install.html');
    assert.equal(bottomInstall.getAttribute('href'), '/install.html#echo-mini-8gb');
    assert.equal(docsLink.getAttribute('href'), '/docs.html?player=echo-mini');
    assert.equal(new URL(docsLink.getAttribute('href'), pageHref).pathname, '/docs.html');
    assert.equal(legacyHrefLink.getAttribute('href'), '/install.html#echo-mini-512');
    assert.equal(new URL(legacyHrefLink.getAttribute('href'), pageHref).pathname, '/install.html');

    // Switching players on /es/ keeps links root-relative
    btns[2].click();
    assert.equal(heroInstall.getAttribute('href'), '/install.html#fosi-neo');
    assert.equal(new URL(heroInstall.getAttribute('href'), pageHref).pathname, '/install.html');
    assert.equal(docsLink.getAttribute('href'), '/docs.html?player=fosi-neo');
    assert.equal(legacyHrefLink.getAttribute('href'), '/install.html#fosi-neo');
  }

  // Local file:// preview retains relative hrefs so opening site/index.html directly still works
  let fileInstall;
  bootSite({
    href: 'file:///tmp/site/index.html',
    storage: new Map([[playerStorageKey, 'echo-mini'], [targetStorageKey, 'echo-mini-8gb']]),
    buildDom(body) {
      fileInstall = new FakeElement('a', { href: 'install.html', 'data-player-route': 'install' });
      body.append(fileInstall);
    },
  });
  assert.equal(fileInstall.getAttribute('href'), 'install.html#echo-mini-8gb');
});

test('family-only ?player=echo-mini preserves saved echo-mini-8gb while explicit targets override storage', () => {
  // 1. Saved echo-mini-8gb + family-only ?player=echo-mini preserves echo-mini-8gb
  const saved8gb = new Map([[playerStorageKey, 'echo-mini'], [targetStorageKey, 'echo-mini-8gb']]);
  let homeInstall;
  const preserved = bootSite({
    href: `${siteOrigin}/?player=echo-mini`,
    storage: saved8gb,
    buildDom(body) {
      homeInstall = new FakeElement('a', { href: '/install.html', 'data-player-route': 'install' });
      body.append(homeInstall);
    },
  });
  assert.equal(preserved.window[playerApiName].get(), 'echo-mini');
  assert.equal(preserved.window[playerApiName].getTarget(), 'echo-mini-8gb');
  assert.equal(saved8gb.get(targetStorageKey), 'echo-mini-8gb');
  assert.equal(homeInstall.getAttribute('href'), '/install.html#echo-mini-8gb');

  // 2. Family-only alias ?player=mini also preserves saved echo-mini-8gb
  const saved8gbAlias = new Map([[playerStorageKey, 'echo-mini'], [targetStorageKey, 'echo-mini-8gb']]);
  const preservedAlias = bootSite({
    href: `${siteOrigin}/docs.html?player=mini`,
    storage: saved8gbAlias,
    buildDom() {},
  });
  assert.equal(preservedAlias.window[playerApiName].getTarget(), 'echo-mini-8gb');
  assert.equal(saved8gbAlias.get(targetStorageKey), 'echo-mini-8gb');

  // 3. Explicit ?player=echo-mini-512 overrides saved echo-mini-8gb
  const override512 = new Map([[playerStorageKey, 'echo-mini'], [targetStorageKey, 'echo-mini-8gb']]);
  let install512;
  const overridden = bootSite({
    href: `${siteOrigin}/?player=echo-mini-512`,
    storage: override512,
    buildDom(body) {
      install512 = new FakeElement('a', { href: '/install.html', 'data-player-route': 'install' });
      body.append(install512);
    },
  });
  assert.equal(overridden.window[playerApiName].get(), 'echo-mini');
  assert.equal(overridden.window[playerApiName].getTarget(), 'echo-mini-512');
  assert.equal(override512.get(targetStorageKey), 'echo-mini-512');
  assert.equal(install512.getAttribute('href'), '/install.html#echo-mini-512');

  // 4. No saved Mini variant + ?player=echo-mini defaults to echo-mini-512
  const emptyStorage = new Map();
  const defaulted = bootSite({
    href: `${siteOrigin}/docs.html?player=echo-mini`,
    storage: emptyStorage,
    buildDom() {},
  });
  assert.equal(defaulted.window[playerApiName].get(), 'echo-mini');
  assert.equal(defaulted.window[playerApiName].getTarget(), 'echo-mini-512');
  assert.equal(emptyStorage.get(targetStorageKey), 'echo-mini-512');
});

// Exercise split releases and URL validation independently of current hardware availability.
function verifiedHardwareFixture() {
  const config = runInNewContext(`${configSource}; ${configGlobalName};`, {});
  config.targets['echo-mini-8gb'].alphaOnly = false;
  config.targets['fosi-neo'].stockInstallVerified = true;
  return config;
}

test('install guide checksum steps and verify block track per-asset .sha256, SHA256SUMS, or absent checksums across ECHO, Mini, and Neo', async () => {
  let echoBox;
  let echoChecksumLink;
  let echoFirstStep;
  let echoUpdateTitle;
  let echoUpdateChecksum;
  let echoVerifyBlock;
  let echoVerifyChecksumFile;
  let mini512Box;
  let mini8gbBox;
  let neoBox;
  let neoAnyChecksum;
  let neoFirstTitle;
  let neoFirstChecksum;
  let neoUpdateChecksum;

  const { window } = bootSite({
    customConfig: verifiedHardwareFixture(),
    href: `${siteOrigin}/install.html`,
    buildDom(body) {
      echoBox = new FakeElement('article', { 'data-player-release-box': 'echo', 'data-release-mode': 'hydrate' });
      echoChecksumLink = new FakeElement('a', { 'data-release-checksum': '', href: `${repoReleases}/download/v1.0.0-rc.3/SHA256SUMS` });
      echoBox.append(
        new FakeElement('h3', { 'data-release-heading': '' }),
        new FakeElement('p', { 'data-release-copy': '' }),
        new FakeElement('a', { 'data-release-download': '', href: `${repoReleases}/download/v1.0.0-rc.3/ECHOECHO.img` }),
        echoChecksumLink,
      );
      echoFirstStep = new FakeElement('li', { 'data-release-first-install-checksum': 'echo', 'data-checksum-mode': 'step' });
      echoUpdateTitle = new FakeElement('strong', { 'data-release-update-step-title': 'echo' });
      echoUpdateChecksum = new FakeElement('span', { 'data-release-update-checksum': 'echo', 'data-checksum-mode': 'sentence' });
      echoVerifyBlock = new FakeElement('details', { 'data-release-verify-block': 'echo' });
      echoVerifyChecksumFile = new FakeElement('code', { 'data-release-update-checksum-file': 'echo' });
      const echoVerifyCmd = new FakeElement('code', { 'data-release-verify-command': 'echo' });
      echoVerifyCmd.append(new FakeElement('span', { class: 'cmd' }));
      echoVerifyBlock.append(echoVerifyCmd, echoVerifyChecksumFile);

      mini512Box = new FakeElement('article', { 'data-player-release-box': 'echo-mini-512' });
      mini8gbBox = new FakeElement('article', { 'data-player-release-box': 'echo-mini-8gb' });
      neoBox = new FakeElement('article', { 'data-player-release-box': 'fosi-neo' });
      neoAnyChecksum = new FakeElement('span', { 'data-release-any-checksum': 'fosi-neo' });
      neoFirstTitle = new FakeElement('strong', { 'data-release-first-install-step-title': 'fosi-neo' });
      neoFirstChecksum = new FakeElement('span', { 'data-release-first-install-checksum': 'fosi-neo', 'data-checksum-mode': 'clause' });
      neoUpdateChecksum = new FakeElement('span', { 'data-release-update-checksum': 'fosi-neo', 'data-checksum-mode': 'clause' });

      body.append(
        echoBox, echoFirstStep, echoUpdateTitle, echoUpdateChecksum, echoVerifyBlock,
        mini512Box, mini8gbBox, neoBox, neoAnyChecksum, neoFirstTitle, neoFirstChecksum, neoUpdateChecksum,
      );
    },
  });

  // (a) Per-asset .sha256 ONLY (no SHA256SUMS anywhere)
  await window[releasesApiName].refresh({
    releases: [
      {
        tag_name: 'v1.1.0',
        prerelease: false,
        draft: false,
        html_url: `${repoReleases}/tag/v1.1.0`,
        assets: [
          { name: 'ECHOECHO.img', browser_download_url: `${repoReleases}/download/v1.1.0/ECHOECHO.img` },
          { name: 'ECHOECHO.img.sha256', browser_download_url: `${repoReleases}/download/v1.1.0/ECHOECHO.img.sha256` },
          { name: mini512Image, browser_download_url: `${repoReleases}/download/v1.1.0/${mini512Image}` },
          { name: mini512StockImage, browser_download_url: `${repoReleases}/download/v1.1.0/${mini512StockImage}` },
          { name: `${mini512StockImage}.sha256`, browser_download_url: `${repoReleases}/download/v1.1.0/${mini512StockImage}.sha256` },
          { name: mini8gbImage, browser_download_url: `${repoReleases}/download/v1.1.0/${mini8gbImage}` },
          { name: `${mini8gbImage}.sha256`, browser_download_url: `${repoReleases}/download/v1.1.0/${mini8gbImage}.sha256` },
          { name: neoImage, browser_download_url: `${repoReleases}/download/v1.1.0/${neoImage}` },
          { name: `${neoImage}.sha256`, browser_download_url: `${repoReleases}/download/v1.1.0/${neoImage}.sha256` },
          { name: neoStockImage, browser_download_url: `${repoReleases}/download/v1.1.0/${neoStockImage}` },
          { name: `${neoStockImage}.sha256`, browser_download_url: `${repoReleases}/download/v1.1.0/${neoStockImage}.sha256` },
        ],
      },
    ],
  });

  assert.equal(echoChecksumLink.hidden, false);
  assert.equal(echoChecksumLink.textContent, 'ECHOECHO.img.sha256 ↓');
  assert.equal(echoFirstStep.hidden, false);
  assert.ok(echoFirstStep.collectText().includes('ECHOECHO.img.sha256'));
  assert.ok(!echoFirstStep.collectText().includes('SHA256SUMS'));
  assert.equal(echoUpdateTitle.textContent, 'Copy and check.');
  assert.equal(echoUpdateChecksum.hidden, false);
  assert.ok(echoUpdateChecksum.collectText().includes('ECHOECHO.img.sha256'));
  assert.ok(!echoUpdateChecksum.collectText().includes('SHA256SUMS'));
  assert.equal(echoVerifyBlock.hidden, false);
  assert.equal(echoVerifyChecksumFile.textContent, 'ECHOECHO.img.sha256');

  assert.ok(mini512Box.collectText().includes(`${mini512StockImage}.sha256`));
  assert.ok(!mini512Box.collectText().includes('SHA256SUMS'));
  assert.ok(mini8gbBox.collectText().includes(`${mini8gbImage}.sha256`));
  assert.ok(!mini8gbBox.collectText().includes('SHA256SUMS'));

  assert.equal(neoAnyChecksum.hidden, false);
  assert.equal(neoFirstTitle.textContent, 'Back up and verify.');
  assert.equal(neoFirstChecksum.hidden, false);
  assert.ok(neoFirstChecksum.collectText().includes(`${neoStockImage}.sha256`));
  assert.ok(!neoFirstChecksum.collectText().includes('SHA256SUMS'));
  assert.equal(neoUpdateChecksum.hidden, false);
  assert.ok(neoUpdateChecksum.collectText().includes(`${neoImage}.sha256`));
  assert.ok(!neoUpdateChecksum.collectText().includes('SHA256SUMS'));

  // (b) SHA256SUMS ONLY
  await window[releasesApiName].refresh({
    releases: [
      {
        tag_name: 'v1.1.1',
        prerelease: false,
        draft: false,
        html_url: `${repoReleases}/tag/v1.1.1`,
        assets: [
          { name: 'ECHOECHO.img', browser_download_url: `${repoReleases}/download/v1.1.1/ECHOECHO.img` },
          { name: mini512Image, browser_download_url: `${repoReleases}/download/v1.1.1/${mini512Image}` },
          { name: mini512StockImage, browser_download_url: `${repoReleases}/download/v1.1.1/${mini512StockImage}` },
          { name: mini8gbImage, browser_download_url: `${repoReleases}/download/v1.1.1/${mini8gbImage}` },
          { name: neoImage, browser_download_url: `${repoReleases}/download/v1.1.1/${neoImage}` },
          { name: neoStockImage, browser_download_url: `${repoReleases}/download/v1.1.1/${neoStockImage}` },
          { name: 'SHA256SUMS', browser_download_url: `${repoReleases}/download/v1.1.1/SHA256SUMS` },
        ],
      },
    ],
  });

  assert.equal(echoFirstStep.hidden, false);
  assert.ok(echoFirstStep.collectText().includes('SHA256SUMS'));
  assert.equal(echoUpdateChecksum.hidden, false);
  assert.ok(echoUpdateChecksum.collectText().includes('SHA256SUMS'));
  assert.equal(echoVerifyBlock.hidden, false);
  assert.equal(echoVerifyChecksumFile.textContent, 'SHA256SUMS');
  assert.ok(mini512Box.collectText().includes('SHA256SUMS'));
  assert.ok(mini8gbBox.collectText().includes('SHA256SUMS'));
  assert.equal(neoFirstChecksum.hidden, false);
  assert.ok(neoFirstChecksum.collectText().includes('SHA256SUMS'));
  assert.equal(neoUpdateChecksum.hidden, false);
  assert.ok(neoUpdateChecksum.collectText().includes('SHA256SUMS'));

  // (c) NO checksum asset at all -> hide verify block and omit all checksum references
  await window[releasesApiName].refresh({
    releases: [
      {
        tag_name: 'v1.1.2',
        prerelease: false,
        draft: false,
        html_url: `${repoReleases}/tag/v1.1.2`,
        assets: [
          { name: 'ECHOECHO.img', browser_download_url: `${repoReleases}/download/v1.1.2/ECHOECHO.img` },
          { name: mini512Image, browser_download_url: `${repoReleases}/download/v1.1.2/${mini512Image}` },
          { name: mini512StockImage, browser_download_url: `${repoReleases}/download/v1.1.2/${mini512StockImage}` },
          { name: mini8gbImage, browser_download_url: `${repoReleases}/download/v1.1.2/${mini8gbImage}` },
          { name: neoImage, browser_download_url: `${repoReleases}/download/v1.1.2/${neoImage}` },
          { name: neoStockImage, browser_download_url: `${repoReleases}/download/v1.1.2/${neoStockImage}` },
        ],
      },
    ],
  });

  assert.equal(echoChecksumLink.hidden, true);
  assert.equal(echoFirstStep.hidden, true);
  assert.equal(echoUpdateTitle.textContent, 'Copy.');
  assert.equal(echoUpdateChecksum.hidden, true);
  assert.equal(echoVerifyBlock.hidden, true);
  assert.ok(!mini512Box.collectText().includes('SHA256SUMS'));
  assert.ok(!mini512Box.collectText().includes('.sha256'));
  assert.ok(!mini8gbBox.collectText().includes('SHA256SUMS'));
  assert.ok(!mini8gbBox.collectText().includes('.sha256'));
  assert.ok(!neoBox.collectText().includes('SHA256SUMS'));
  assert.ok(!neoBox.collectText().includes('.sha256'));
  assert.equal(neoAnyChecksum.hidden, true);
  assert.equal(neoFirstTitle.textContent, 'Back up.');
  assert.equal(neoFirstChecksum.hidden, true);
  assert.equal(neoUpdateChecksum.hidden, true);
});

test('stock-only release does not displace an older usable firmware update (and vice versa) for Mini and Neo', async () => {
  let mini512Box;
  let neoBox;
  let neoFirstChecksum;
  let neoUpdateChecksum;

  const { window } = bootSite({
    customConfig: verifiedHardwareFixture(),
    href: `${siteOrigin}/install.html`,
    buildDom(body) {
      mini512Box = new FakeElement('article', { 'data-player-release-box': 'echo-mini-512' });
      neoBox = new FakeElement('article', { 'data-player-release-box': 'fosi-neo' });
      neoFirstChecksum = new FakeElement('span', { 'data-release-first-install-checksum': 'fosi-neo', 'data-checksum-mode': 'clause' });
      neoUpdateChecksum = new FakeElement('span', { 'data-release-update-checksum': 'fosi-neo', 'data-checksum-mode': 'clause' });
      body.append(mini512Box, neoBox, neoFirstChecksum, neoUpdateChecksum);
    },
  });

  const baseRelease = {
    tag_name: 'v1.1.0',
    prerelease: false,
    draft: false,
    html_url: `${repoReleases}/tag/v1.1.0`,
    assets: [
      { name: mini512Image, browser_download_url: `${repoReleases}/download/v1.1.0/${mini512Image}` },
      { name: mini512StockImage, browser_download_url: `${repoReleases}/download/v1.1.0/${mini512StockImage}` },
      { name: mini8gbImage, browser_download_url: `${repoReleases}/download/v1.1.0/${mini8gbImage}` },
      { name: neoImage, browser_download_url: `${repoReleases}/download/v1.1.0/${neoImage}` },
      { name: neoStockImage, browser_download_url: `${repoReleases}/download/v1.1.0/${neoStockImage}` },
      { name: 'SHA256SUMS', browser_download_url: `${repoReleases}/download/v1.1.0/SHA256SUMS` },
    ],
  };

  // Newer stock-only release (MINIV898.IMG & DP3_V898.IMG ONLY, per-asset checksums only)
  const newerStockOnly = {
    tag_name: 'v1.1.1',
    prerelease: false,
    draft: false,
    html_url: `${repoReleases}/tag/v1.1.1`,
    assets: [
      { name: mini512StockImage, browser_download_url: `${repoReleases}/download/v1.1.1/${mini512StockImage}` },
      { name: `${mini512StockImage}.sha256`, browser_download_url: `${repoReleases}/download/v1.1.1/${mini512StockImage}.sha256` },
      { name: neoStockImage, browser_download_url: `${repoReleases}/download/v1.1.1/${neoStockImage}` },
      { name: `${neoStockImage}.sha256`, browser_download_url: `${repoReleases}/download/v1.1.1/${neoStockImage}.sha256` },
    ],
  };

  await window[releasesApiName].refresh({ releases: [newerStockOnly, baseRelease] });

  const mini512 = window[releasesApiName].get('echo-mini-512');
  const mini8gb = window[releasesApiName].get('echo-mini-8gb');
  const neo = window[releasesApiName].get('fosi-neo');

  // Usable firmware updates from v1.1.0 are NOT displaced by stock-only v1.1.1
  assert.equal(mini512.update.primary.tag, 'v1.1.0');
  assert.equal(mini512.update.primary.assetName, mini512Image);
  assert.equal(mini512.firstInstall.primary.tag, 'v1.1.1');
  assert.equal(mini512.firstInstall.primary.assetName, mini512StockImage);
  assert.equal(mini512.primary.assetName, mini512Image);

  assert.equal(mini8gb.update.primary.tag, 'v1.1.0');
  assert.equal(mini8gb.update.primary.assetName, mini8gbImage);

  assert.equal(neo.update.primary.tag, 'v1.1.0');
  assert.equal(neo.update.primary.assetName, neoImage);
  assert.equal(neo.firstInstall.primary.tag, 'v1.1.1');
  assert.equal(neo.firstInstall.primary.assetName, neoStockImage);
  assert.equal(neo.primary.assetName, neoImage);

  // Cards and checksum steps bind each track strictly to its own release & checksum
  assert.ok(mini512Box.collectText().includes(`First install v1.1.1 (${mini512StockImage})`));
  assert.ok(mini512Box.collectText().includes(`Update v1.1.0 (${mini512Image})`));
  assert.ok(neoBox.collectText().includes(`First install v1.1.1 (${neoStockImage})`));
  assert.ok(neoBox.collectText().includes(`Update v1.1.0 (${neoImage})`));
  assert.ok(neoFirstChecksum.collectText().includes(`${neoStockImage}.sha256`));
  assert.ok(neoUpdateChecksum.collectText().includes('SHA256SUMS'));

  // Vice versa: newer update-only v1.1.2 does NOT displace v1.1.1 first-install candidate
  const newerUpdateOnly = {
    tag_name: 'v1.1.2',
    prerelease: false,
    draft: false,
    html_url: `${repoReleases}/tag/v1.1.2`,
    assets: [
      { name: mini512Image, browser_download_url: `${repoReleases}/download/v1.1.2/${mini512Image}` },
      { name: neoImage, browser_download_url: `${repoReleases}/download/v1.1.2/${neoImage}` },
    ],
  };

  await window[releasesApiName].refresh({ releases: [newerUpdateOnly, newerStockOnly, baseRelease] });
  const neoAfter = window[releasesApiName].get('fosi-neo');
  assert.equal(neoAfter.update.primary.tag, 'v1.1.2');
  assert.equal(neoAfter.update.primary.assetName, neoImage);
  assert.equal(neoAfter.update.primary.checksumName, null);
  assert.equal(neoAfter.firstInstall.primary.tag, 'v1.1.1');
  assert.equal(neoAfter.firstInstall.primary.assetName, neoStockImage);
  assert.equal(neoAfter.firstInstall.primary.checksumName, `${neoStockImage}.sha256`);
  assert.equal(neoFirstChecksum.hidden, false);
  assert.equal(neoUpdateChecksum.hidden, true);

  // Stock-only release with no firmware update anywhere never puts stock image in update slot
  await window[releasesApiName].refresh({ releases: [newerStockOnly] });
  const neoStockOnly = window[releasesApiName].get('fosi-neo');
  assert.equal(neoStockOnly.update.primary, null);
  assert.equal(neoStockOnly.primary.assetName, null);
  assert.equal(neoStockOnly.primary.downloadUrl, null);
  assert.equal(neoStockOnly.firstInstall.primary.assetName, neoStockImage);
  assert.ok(neoBox.collectText().includes(`First install (${neoStockImage})`));
  assert.ok(neoBox.collectText().includes('from stock firmware only'));
});

test('SemVer parser accepts build metadata, ignores it in precedence, and compares large numeric identifiers losslessly', () => {
  const { window } = bootSite({
    href: `${siteOrigin}/install.html`,
    buildDom() {},
  });

  const api = window[releasesApiName];

  // Valid build metadata
  const withBuild = api.parseVersionTag('v1.2.0+build.1');
  assert.ok(withBuild);
  assert.equal(withBuild.tag, 'v1.2.0+build.1');
  assert.equal(withBuild.version, '1.2.0+build.1');
  assert.equal(withBuild.buildMetadata, 'build.1');
  assert.equal(withBuild.channel, 'stable');

  const preWithBuild = api.parseVersionTag('v1.2.0-rc.1+20261210.001');
  assert.ok(preWithBuild);
  assert.equal(preWithBuild.tag, 'v1.2.0-rc.1+20261210.001');
  assert.equal(preWithBuild.channel, 'rc');
  assert.equal(preWithBuild.buildMetadata, '20261210.001');

  // Invalid build metadata rejected
  assert.equal(api.parseVersionTag('v1.2.0+'), null);
  assert.equal(api.parseVersionTag('v1.2.0+build..1'), null);
  assert.equal(api.parseVersionTag('v1.2.0+build.1.'), null);

  // SemVer 2.0.0 build metadata precedence equality
  assert.equal(api.compareSemver('v1.2.0+build.1', 'v1.2.0+build.2'), 0);
  assert.equal(api.compareSemver('v1.2.0+build.1', 'v1.2.0'), 0);
  assert.equal(api.compareSemver('v1.2.0-alpha.1+exp.1', 'v1.2.0-alpha.1+exp.99'), 0);

  // Release with build metadata is NOT dropped and retains original tag in label/URL
  const resolved = api.resolveTarget('fosi-neo', [
    {
      tag_name: 'v1.2.0+build.1',
      prerelease: false,
      draft: false,
      html_url: `${repoReleases}/tag/v1.2.0%2Bbuild.1`,
      assets: [
        { name: neoImage, browser_download_url: `${repoReleases}/download/v1.2.0%2Bbuild.1/${neoImage}` },
      ],
    },
  ]);
  assert.equal(resolved.primary.tag, 'v1.2.0+build.1');
  assert.equal(resolved.primary.downloadUrl, `${repoReleases}/download/v1.2.0%2Bbuild.1/${neoImage}`);

  // Large numeric identifiers (> Number.MAX_SAFE_INTEGER = 9007199254740991) compare losslessly
  assert.equal(api.compareSemver('v9007199254740993.0.0', 'v9007199254740992.0.0'), 1);
  assert.equal(api.compareSemver('v1.9007199254740993.0', 'v1.9007199254740992.0'), 1);
  assert.equal(api.compareSemver('v1.0.9007199254740993', 'v1.0.9007199254740992'), 1);
  assert.equal(api.compareSemver('v1.2.0-rc.9007199254740993', 'v1.2.0-rc.9007199254740992'), 1);
  assert.equal(api.compareSemver('v1.2.0-rc.9007199254740992', 'v1.2.0-rc.9007199254740993'), -1);
});

test('hydrated full-size ECHO card and first-install notice expose independently resolved first-install and update tracks', async () => {
  let box;
  let actions;
  let meta;
  let heading;
  let copy;
  let downloadLink;
  let checksumLink;
  let notesLink;
  let stockNotice;

  const { window } = bootSite({
    href: `${siteOrigin}/install.html`,
    buildDom(body) {
      box = new FakeElement('article', { 'data-player-release-box': 'echo', 'data-release-mode': 'hydrate' });
      const badge = new FakeElement('span', { class: 'release-badge release-badge--rc', 'data-release-badge-slot': '' });
      heading = new FakeElement('h3', { 'data-release-heading': '' });
      copy = new FakeElement('p', { 'data-release-copy': '' });
      actions = new FakeElement('div', { class: 'download-actions' });
      downloadLink = new FakeElement('a', { 'data-release-download': '', href: `${repoReleases}/download/v1.0.0/ECHOECHO.img` });
      checksumLink = new FakeElement('a', { 'data-release-checksum': '', href: `${repoReleases}/download/v1.0.0/SHA256SUMS` });
      actions.append(downloadLink, checksumLink);
      meta = new FakeElement('div', { class: 'download-meta' });
      notesLink = new FakeElement('a', { 'data-release-notes': '', href: `${repoReleases}/tag/v1.0.0` });
      meta.append(notesLink);
      box.append(badge, heading, copy, actions, meta);
      stockNotice = new FakeElement('p', { class: 'callout', 'data-release-stock-notice': 'echo', hidden: true });
      body.append(box, stockNotice);
    },
  });

  await window[releasesApiName].refresh({
    releases: [
      {
        tag_name: 'v1.1.0',
        prerelease: false,
        draft: false,
        html_url: `${repoReleases}/tag/v1.1.0`,
        assets: [
          { name: 'GNRECHO.IMG', browser_download_url: `${repoReleases}/download/v1.1.0/GNRECHO.IMG` },
          { name: 'GNRECHO.IMG.sha256', browser_download_url: `${repoReleases}/download/v1.1.0/GNRECHO.IMG.sha256` },
        ],
      },
      {
        tag_name: 'v1.0.0',
        prerelease: false,
        draft: false,
        html_url: `${repoReleases}/tag/v1.0.0`,
        assets: [
          { name: 'ECHOECHO.img', browser_download_url: `${repoReleases}/download/v1.0.0/ECHOECHO.img` },
          { name: 'SHA256SUMS', browser_download_url: `${repoReleases}/download/v1.0.0/SHA256SUMS` },
        ],
      },
    ],
  });

  assert.equal(heading.textContent, `${brandName} v1.1.0 / v1.0.0`);
  assert.equal(downloadLink.getAttribute('href'), `${repoReleases}/download/v1.1.0/GNRECHO.IMG`);
  assert.equal(checksumLink.getAttribute('href'), `${repoReleases}/download/v1.1.0/GNRECHO.IMG.sha256`);
  const extraLinks = actions.querySelectorAll('[data-release-extra]');
  assert.equal(extraLinks.length, 2);
  assert.equal(extraLinks[0].getAttribute('href'), `${repoReleases}/download/v1.0.0/ECHOECHO.img`);
  assert.equal(extraLinks[1].getAttribute('href'), `${repoReleases}/download/v1.0.0/SHA256SUMS`);
  assert.match(copy.collectText(), /ECHOECHO\.img\s+\(v1\.0\.0\)/);
  assert.match(copy.collectText(), /GNRECHO\.IMG\s+\(v1\.1\.0\)/);
  assert.match(copy.collectText(), /SHA256SUMS/);
  assert.match(copy.collectText(), /GNRECHO\.IMG\.sha256/);
  assert.equal(stockNotice.hidden, false);
  const noticeLinks = stockNotice.querySelectorAll('a');
  assert.equal(noticeLinks.length, 2);
  assert.equal(noticeLinks[0].getAttribute('href'), `${repoReleases}/download/v1.0.0/ECHOECHO.img`);
  assert.equal(noticeLinks[1].getAttribute('href'), `${repoReleases}/download/v1.0.0/SHA256SUMS`);

  // Refreshing from split v1.1.0 / v1.0.0 to unified v1.2.0 must update release-notes label and URL together.
  await window[releasesApiName].refresh({
    releases: [
      {
        tag_name: 'v1.2.0',
        prerelease: false,
        draft: false,
        html_url: `${repoReleases}/tag/v1.2.0`,
        assets: [
          { name: 'ECHOECHO.img', browser_download_url: `${repoReleases}/download/v1.2.0/ECHOECHO.img` },
          { name: 'SHA256SUMS', browser_download_url: `${repoReleases}/download/v1.2.0/SHA256SUMS` },
        ],
      },
    ],
  });

  assert.equal(notesLink.getAttribute('href'), `${repoReleases}/tag/v1.2.0`);
  assert.equal(notesLink.textContent, 'Firmware v1.2.0 release notes ↗');
  assert.equal(meta.querySelectorAll('[data-release-extra]').length, 0);
});

test('partial live GitHub feed verifies pinned first-install tag directly instead of hiding it', async () => {
  const requestedUrls = [];
  const { window } = bootSite({
    href: `${siteOrigin}/install.html`,
    buildDom() {},
  });

  const pinnedTag = window[releasesApiName].get('echo').primary.tag;
  const mockFetch = async (url) => {
    requestedUrls.push(url);
    if (url.includes(`/tags/${encodeURIComponent(pinnedTag)}`)) {
      return {
        ok: true,
        json: async () => ({
          tag_name: pinnedTag,
          prerelease: false,
          draft: false,
          html_url: `${repoReleases}/tag/${pinnedTag}`,
          assets: [
            { name: 'ECHOECHO.img', browser_download_url: `${repoReleases}/download/${pinnedTag}/ECHOECHO.img` },
            { name: 'SHA256SUMS', browser_download_url: `${repoReleases}/download/${pinnedTag}/SHA256SUMS` },
          ],
        }),
      };
    }
    return {
      ok: true,
      json: async () => [
        {
          tag_name: 'v1.1.0-alpha.1',
          prerelease: true,
          draft: false,
          html_url: `${repoReleases}/tag/v1.1.0-alpha.1`,
          assets: [
            { name: 'GNRECHO.IMG', browser_download_url: `${repoReleases}/download/v1.1.0-alpha.1/GNRECHO.IMG` },
          ],
        },
      ],
    };
  };

  await window[releasesApiName].refresh({ force: true, fetch: mockFetch });
  const echoInfo = window[releasesApiName].get('echo');
  assert.equal(echoInfo.update.primary.tag, pinnedTag);
  assert.equal(echoInfo.update.preview.tag, 'v1.1.0-alpha.1');
  assert.equal(echoInfo.firstInstall.primary.tag, pinnedTag);
  assert.equal(echoInfo.firstInstall.primary.assetName, 'ECHOECHO.img');
  assert.equal(echoInfo.firstInstall.primary.checksumName, 'SHA256SUMS');
  assert.ok(requestedUrls.some((u) => u.includes(`/tags/${encodeURIComponent(pinnedTag)}`)));
});

test('live pagination discovers unpinned targets on page 2, verifies pinned tags when absent, and honors removed assets', async () => {
  // Case A: Full page 1 has ECHO only, page 2 has Fosi DAP Neo (which has no pinned tag).
  const urlsA = [];
  const { window: winA } = bootSite({ href: `${siteOrigin}/install.html`, buildDom() {} });
  await winA[releasesApiName].refresh({
    force: true,
    apiUrl: `https://api.github.com/repos/0x${maker}/${brand}/releases?per_page=1`,
    fetch: async (url) => {
      urlsA.push(url);
      if (url.includes('page=2')) {
        return {
          ok: true,
          json: async () => [
            {
              tag_name: 'v1.1.0-alpha.1',
              prerelease: true,
              draft: false,
              html_url: `${repoReleases}/tag/v1.1.0-alpha.1`,
              assets: [
                { name: neoImage, browser_download_url: `${repoReleases}/download/v1.1.0-alpha.1/${neoImage}` },
                { name: neoStockImage, browser_download_url: `${repoReleases}/download/v1.1.0-alpha.1/${neoStockImage}` },
              ],
            },
          ],
        };
      }
      if (url.includes('page=3')) {
        return { ok: true, json: async () => [] };
      }
      return {
        ok: true,
        json: async () => [
          {
            tag_name: 'v1.0.0',
            prerelease: false,
            draft: false,
            html_url: `${repoReleases}/tag/v1.0.0`,
            assets: [
              { name: 'ECHOECHO.img', browser_download_url: `${repoReleases}/download/v1.0.0/ECHOECHO.img` },
              { name: 'SHA256SUMS', browser_download_url: `${repoReleases}/download/v1.0.0/SHA256SUMS` },
            ],
          },
        ],
      };
    },
  });
  assert.ok(urlsA.some((u) => u.includes('page=2')), urlsA);
  assert.equal(winA[releasesApiName].get('fosi-neo').update.primary.tag, 'v1.1.0-alpha.1');
  assert.equal(winA[releasesApiName].get('fosi-neo').firstInstall.primary.assetName, neoStockImage);

  // Case B: Successful feed with ONLY Neo still triggers pinned ECHO tag check (manifest doesn't suppress it),
  // and if GitHub returns the pinned ECHO tag with only SHA256SUMS, removed ECHOECHO.img is NOT resurrected.
  const urlsB = [];
  const { window: winB } = bootSite({ href: `${siteOrigin}/install.html`, buildDom() {} });
  const pinnedTag = winB[releasesApiName].get('echo').primary.tag;
  await winB[releasesApiName].refresh({
    force: true,
    apiUrl: `https://api.github.com/repos/0x${maker}/${brand}/releases?per_page=100`,
    fetch: async (url) => {
      urlsB.push(url);
      if (url.includes(`/tags/${encodeURIComponent(pinnedTag)}`)) {
        return {
          ok: true,
          json: async () => ({
            tag_name: pinnedTag,
            prerelease: true,
            draft: false,
            html_url: `${repoReleases}/tag/${pinnedTag}`,
            assets: [
              { name: 'SHA256SUMS', browser_download_url: `${repoReleases}/download/${pinnedTag}/SHA256SUMS` },
            ],
          }),
        };
      }
      return {
        ok: true,
        json: async () => [
          {
            tag_name: 'v1.1.0-alpha.1',
            prerelease: true,
            draft: false,
            html_url: `${repoReleases}/tag/v1.1.0-alpha.1`,
            assets: [
              { name: neoImage, browser_download_url: `${repoReleases}/download/v1.1.0-alpha.1/${neoImage}` },
            ],
          },
        ],
      };
    },
  });
  assert.ok(urlsB.some((u) => u.includes(`/tags/${encodeURIComponent(pinnedTag)}`)), urlsB);
  assert.equal(winB[releasesApiName].get('echo').primary, null);
  assert.equal(winB[releasesApiName].get('echo').firstInstall.primary, null);
});

test('a release list with a missing part is shown but not kept for the next page', async () => {
  const entry = (tag, ...names) => ({
    tag_name: tag, prerelease: false, draft: false, html_url: `${repoReleases}/tag/${tag}`,
    assets: names.map((name) => ({ name, browser_download_url: `${repoReleases}/download/${tag}/${name}` })),
  });
  const ok = (value) => ({ ok: true, json: async () => value });
  const visit = async (later) => {
    const session = new Map();
    const { window } = bootSite({ href: `${siteOrigin}/install.html`, session, buildDom() {} });
    await window[releasesApiName].refresh({
      force: true,
      apiUrl: `https://api.github.com/repos/0x${maker}/${brand}/releases?per_page=1`,
      fetch: async (url) => (/page=[23]|\/tags\//.test(url) ? later(url) : ok([entry('v1.0.0', 'ECHOECHO.img')])),
    });
    assert.equal(window[releasesApiName].get('echo').primary.tag, 'v1.0.0');
    return session.size;
  };
  const isTag = (url) => url.includes('/tags/');
  const gone = { ok: false, status: 404 };
  const limited = { ok: false, status: 403 };
  const offline = () => { throw new Error('offline'); };
  assert.equal(await visit((url) => (isTag(url) ? gone : ok([]))), 1);
  assert.equal(await visit((url) => (isTag(url) ? gone : limited)), 0);
  assert.equal(await visit((url) => (isTag(url) ? gone : offline())), 0);
  assert.equal(await visit((url) => (isTag(url) ? gone : ok({ message: 'busy' }))), 0);
});

test('a pinned release that could not be checked is looked up again on the next page', async () => {
  const visit = async (answer) => {
    const session = new Map();
    const { window } = bootSite({ href: `${siteOrigin}/install.html`, session, buildDom() {} });
    let asked = 0;
    await window[releasesApiName].refresh({
      force: true,
      apiUrl: `https://api.github.com/repos/0x${maker}/${brand}/releases?per_page=100`,
      fetch: async (url) => {
        if (!url.includes('/tags/')) return { ok: true, json: async () => [] };
        asked++;
        return answer();
      },
    });
    assert.ok(asked > 0);
    return session.size;
  };
  assert.equal(await visit(() => ({ ok: false, status: 404 })), 1);
  assert.equal(await visit(() => ({ ok: false, status: 503 })), 0);
  assert.equal(await visit(() => { throw new Error('offline'); }), 0);
});

test('the header player menu persists selection, refreshes release labels, and switches player-scoped routes', async () => {
  const { window, document, storage, dispatched, navigations } = bootSite({
    href: `${siteOrigin}/echo/comparison.html?compare=all&weight=audio#codecs`,
    buildDom(body) {
      body.setAttribute('data-default-player', 'echo');
      const header = new FakeElement('header', { class: 'header' });
      header.append(new FakeElement('a', { class: 'brand', href: '/' }));
      body.append(header, new FakeElement('main'));
    },
  });
  const header = document.querySelector('header.header');
  const menu = document.querySelector('.player-funnel');
  assert.equal(menu.tagName, 'DETAILS');
  assert.equal(header.children[1], menu);
  assert.equal(menu.querySelector('.player-funnel-trigger').getAttribute('aria-label'), 'Choose your player: Snowsky ECHO');
  assert.equal(menu.querySelector('.player-funnel-current').textContent, 'ECHO');
  assert.equal(menu.querySelector('.player-funnel-release').textContent, `${stableTag} Stable · Early Preview`);
  await window[releasesApiName].refresh({
    releases: [
      {
        tag_name: 'v1.0.2',
        prerelease: false,
        assets: [{ name: 'ECHOECHO.img', browser_download_url: `${repoReleases}/download/v1.0.2/ECHOECHO.img` }],
      },
      {
        tag_name: 'v1.1.0-alpha.1',
        prerelease: true,
        assets: [{ name: neoImage, browser_download_url: `${repoReleases}/download/v1.1.0-alpha.1/${neoImage}` }],
      },
    ],
  });
  assert.equal(menu.querySelector('.player-funnel-release').textContent, 'v1.0.2 Stable · Early Preview');
  const options = menu.querySelectorAll('[data-player-choice]');
  assert.equal(options[0].getAttribute('aria-pressed'), 'true');
  const selectionEvents = dispatched.length;
  menu.open = true;
  options[2].click();
  assert.equal(menu.open, false);
  assert.equal(window[playerApiName].get(), 'fosi-neo');
  assert.equal(menu.querySelector('.player-funnel-current').textContent, 'DAP Neo');
  assert.equal(options[2].getAttribute('aria-pressed'), 'true');
  assert.equal(menu.querySelector('.player-funnel-release').textContent, 'v1.1.0-alpha.1 Preview');
  assert.equal(storage.get(playerStorageKey), 'fosi-neo');
  assert.equal(storage.get(targetStorageKey), 'fosi-neo');
  // Leaving the route must not let page scripts react first and rewrite the current history entry.
  assert.equal(dispatched.slice(selectionEvents).some(({ type }) => type === playerChangeEvent), false);
  assert.deepEqual(menu.querySelectorAll('a').map(link => link.getAttribute('href')), ['/players.html']);
  assert.deepEqual(navigations, [`${siteOrigin}/fosi-dap-neo/comparison.html?weight=audio#codecs`]);
});

test('header dropdown keys focus options without selecting or navigating', () => {
  const { document, window, storage, dispatched, navigations } = bootSite({
    href: `${siteOrigin}/echo/comparison.html`,
    buildDom(body) {
      body.append(new FakeElement('header', { class: 'header' }));
    },
  });
  const menu = document.querySelector('.player-funnel');
  const options = menu.querySelectorAll('[data-player-choice]');
  const savedSelection = [...storage];
  const selectionEvents = dispatched.length;
  menu.open = true;
  for (const [from, key, to] of [
    [0, 'ArrowDown', 1],
    [1, 'ArrowRight', 2],
    [2, 'ArrowUp', 1],
    [1, 'ArrowLeft', 0],
    [0, 'End', options.length - 1],
    [options.length - 1, 'Home', 0],
  ]) {
    for (const option of options) option.focused = false;
    assert.equal(options[from].dispatch('keydown', { key }).defaultPrevented, true);
    assert.deepEqual(options.filter(option => option.focused), [options[to]]);
    assert.equal(menu.open, true);
    assert.equal(window[playerApiName].get(), 'echo');
  }
  assert.deepEqual([...storage], savedSelection);
  assert.deepEqual(dispatched.slice(selectionEvents), []);
  assert.deepEqual(navigations, []);
});

test('header dropdown selection returns focus to the trigger on the same page', () => {
  const { document, window, navigations } = bootSite({
    href: `${siteOrigin}/comparison.html`,
    buildDom(body) {
      body.append(new FakeElement('header', { class: 'header' }));
    },
  });
  const menu = document.querySelector('.player-funnel');
  const trigger = menu.querySelector('.player-funnel-trigger');
  const option = menu.querySelector('[data-player-choice="fosi-neo"]');
  menu.open = true;
  option.focus();
  option.click();
  assert.equal(menu.open, false);
  assert.equal(trigger.focused, true);
  assert.equal(trigger.getAttribute('aria-label'), 'Choose your player: Fosi Audio DAP Neo');
  assert.equal(window[playerApiName].get(), 'fosi-neo');
  assert.deepEqual(navigations, []);
});

test('the first 1.1.0 alpha release replaces upcoming placeholders without offering an emulator build', async () => {
  const { document, window } = bootSite({
    href: `${siteOrigin}/firmware.html`,
    buildDom(body) {
      for (const target of ['echo', 'echo-mini-512', 'echo-mini-8gb', 'fosi-neo']) {
        body.append(new FakeElement('article', { 'data-player-release-box': target }));
      }
      body.append(new FakeElement('article', { 'data-player-preview-box': 'echo' }));
    },
  });
  const preview = document.querySelector('[data-player-preview-box="echo"]');
  assert.equal(preview.querySelector('.release-badge').textContent, 'Early Preview');
  const tag = 'v1.1.0-alpha';
  await window[releasesApiName].refresh({
    releases: [
      {
        tag_name: 'v1.0.0',
        prerelease: false,
        assets: [{ name: 'ECHOECHO.img', browser_download_url: `${repoReleases}/download/v1.0.0/ECHOECHO.img` }],
      },
      {
        tag_name: tag,
        prerelease: true,
        assets: ['GNRECHO.IMG', mini512Image, mini8gbImage, neoImage].map(name => ({
          name,
          browser_download_url: `${repoReleases}/download/${tag}/${name}`,
        })),
      },
    ],
  });
  for (const target of ['echo', 'echo-mini-512', 'echo-mini-8gb', 'fosi-neo']) {
    assert.equal(window[releasesApiName].get(target).upcoming, null, target);
    const box = document.querySelector(`[data-player-release-box="${target}"]`);
    assert.doesNotMatch(box.collectText(), /Early Preview/);
  }
  assert.equal(preview.hidden, false);
  assert.equal(preview.querySelector('.release-badge').textContent, 'v1.1.0-alpha Preview');
});

test('every page with the shared header gets the player menu, in the header\'s language', () => {
  for (const [path, lang] of [
    ['/', 'en'], ['/es/', 'es'], ['/build.html', 'en'], ['/themes.html', 'en'], ['/echo/themes.html', 'en'],
    ['/studio.html', 'en'], ['/languages.html', 'en'], ['/changelog.html', 'en'], ['/brand.html', 'en'],
    ['/players.html', 'en'], ['/fosi-dap-neo/', 'en'], ['/vs-podium.html', 'en'],
  ]) {
    const { document } = bootSite({
      href: siteOrigin + path,
      lang,
      buildDom(body) {
        body.append(new FakeElement('header', { class: 'header' }),
          new FakeElement('div', { 'data-player-switcher': '', 'data-player-funnel-alternate': '' }));
      },
    });
    assert.ok(document.querySelector('.player-funnel'), path);
    assert.equal(document.documentElement.dataset.playerFunnel, 'true', path);
  }
  const { document } = bootSite({
    href: `${siteOrigin}/es/`,
    lang: 'es',
    buildDom(body) {
      body.append(new FakeElement('header', {
        class: 'header', 'data-menu-player': 'Tu reproductor', 'data-menu-version': `Versión de ${brandName}`,
        'data-menu-all': 'Todos los reproductores →', 'data-menu-choose': 'Elige tu reproductor',
      }));
    },
  });
  const menu = document.querySelector('.player-funnel');
  assert.equal(menu.querySelector('.player-funnel-head .player-switcher-label').textContent, 'Tu reproductor');
  assert.equal(menu.querySelector('.player-funnel-all').textContent, 'Todos los reproductores →');
  assert.equal(menu.querySelector('.player-funnel-tracks').getAttribute('aria-label'), `Versión de ${brandName}`);
  assert.equal(menu.querySelector('.player-funnel-trigger').getAttribute('aria-label'), 'Elige tu reproductor: Snowsky ECHO');
});

test('stock return, shop links, and screen attributes follow the active model', () => {
  const { window, document, navigations } = bootSite({
    href: `${siteOrigin}/echo/comparison.html#codecs`,
    loadConfig: false,
    buildDom(body) {
      body.setAttribute('data-default-player', 'echo');
      body.append(
        new FakeElement('a', { 'data-player-route': 'stock-return', href: 'install.html#return-to-stock' }),
        new FakeElement('a', { 'data-player-shop': '' }),
        new FakeElement('img', { 'data-player-field': 'media.hero', 'data-player-field-attr': 'src' }),
      );
    },
  });
  const api = window[playerApiName];
  const stock = document.querySelector('[data-player-route]');
  const shop = document.querySelector('[data-player-shop]');
  const image = document.querySelector('[data-player-field]');
  assert.equal(stock.getAttribute('href'), '/echo/install.html#return-to-stock');
  api.set('echo-mini-8gb');
  assert.equal(stock.getAttribute('href'), '/echo-mini/recovery.html#echo-mini-8gb');
  assert.equal(shop.textContent, 'View ECHO MINI 8 GB on Amazon');
  assert.equal(shop.getAttribute('href'), `https://www.amazon.com/dp/B0FCRML8L5?${shopTag}`);
  api.set('echo-mini-512');
  assert.equal(stock.getAttribute('href'), '/echo-mini/recovery.html#echo-mini-512');
  assert.equal(shop.hidden, true);
  assert.equal(shop.getAttribute('href'), null);
  assert.equal(image.getAttribute('src'), '/assets/screens/echo-mini/now-playing-spectrum.png');
  api.set('fosi-neo', { navigate: true });
  assert.equal(stock.getAttribute('href'), '/fosi-dap-neo/install.html#fosi-neo-return-to-stock');
  assert.equal(shop.getAttribute('href'), `https://www.amazon.com/dp/B0HHD6NKCF?${shopTag}`);
  assert.equal(image.getAttribute('src'), '/assets/screens/fosi-neo/now-playing-spectrum.png');
  assert.deepEqual(navigations, [`${siteOrigin}/fosi-dap-neo/comparison.html#codecs`]);
});

test('the changelog keeps the beta link, filtered entries, and product query in sync', () => {
  const { document, window, changeHash } = bootSite({
    href: `${siteOrigin}/changelog.html?product=firmware&ref=guide#companion-new`,
    buildDom(body) {
      const bar = new FakeElement('div', { 'data-changelog-filters': '' });
      for (const kind of ['all', 'firmware', 'companion']) {
        bar.append(new FakeElement('button', { 'data-changelog-filter': kind }));
      }
      const link = new FakeElement('a', { href: '#earlier-betas' });
      const item = new FakeElement('li');
      item.append(link);
      const betas = new FakeElement('section', { id: 'earlier-betas' });
      betas.append(new FakeElement('details', { id: 'firmware-beta', 'data-changelog-kind': 'firmware' }));
      const companion = new FakeElement('section', { id: 'companion-new', 'data-changelog-kind': 'companion' });
      body.append(bar, item, betas, companion);
    },
  });
  const search = () => new URLSearchParams(window.location.search);
  const earlier = document.getElementById('earlier-betas');
  const betaLink = document.querySelector('a[href="#earlier-betas"]').closest('li');
  assert.equal(search().get('product'), 'companion');
  assert.equal(earlier.hidden, true);
  assert.equal(betaLink.hidden, true);

  changeHash('#firmware-beta');
  assert.equal(search().get('product'), 'firmware');
  assert.equal(search().get('ref'), 'guide');
  assert.equal(earlier.hidden, false);
  assert.equal(betaLink.hidden, false);

  document.querySelector('[data-changelog-filter="companion"]').click();
  assert.equal(window.location.hash, '');
  assert.equal(search().get('product'), 'companion');
  document.querySelector('[data-changelog-filter="all"]').click();
  assert.equal(search().has('product'), false);
  assert.equal(betaLink.hidden, false);
});

test('isTrustedReleaseUrl rejects path traversal, encoded traversal, backslashes, and credentials', async () => {
  const { window } = bootSite({
    customConfig: verifiedHardwareFixture(),
    href: `${siteOrigin}/install.html`,
    buildDom() {},
  });

  await window[releasesApiName].refresh({
    releases: [
      {
        tag_name: 'v1.1.0-alpha.2',
        prerelease: true,
        draft: false,
        html_url: `${repoReleases}/../../../attacker/repo/releases/tag/v1.1.0-alpha.2`,
        assets: [
          {
            name: neoImage,
            browser_download_url: `${repoReleases}/../../../attacker/repo/releases/download/v1.1.0-alpha.2/${neoImage}`,
          },
          {
            name: neoStockImage,
            browser_download_url: `${repoReleases}/%2e%2e/%2e%2e/attacker/repo/releases/download/v1.1.0-alpha.2/${neoStockImage}`,
          },
          {
            name: 'SHA256SUMS',
            browser_download_url: `https://user:pass@github.com/0x${maker}/${brand}/releases/download/v1.1.0-alpha.2/SHA256SUMS`,
          },
        ],
      },
      {
        tag_name: 'v1.1.0-alpha.1',
        prerelease: true,
        draft: false,
        html_url: `${repoReleases}/tag/v1.1.0-alpha.1%2f..%2f..%2fattacker`,
        assets: [
          {
            name: mini512Image,
            browser_download_url: `${repoReleases}\\..\\..\\attacker\\${mini512Image}`,
          },
          {
            name: mini8gbImage,
            browser_download_url: `${repoReleases}/download%5c..%5cattacker/${mini8gbImage}`,
          },
        ],
      },
    ],
  });

  const neoRel = window[releasesApiName].get('fosi-neo');
  assert.equal(neoRel.primary.releaseUrl, `${repoReleases}/tag/v1.1.0-alpha.2`);
  assert.equal(neoRel.primary.downloadUrl, `${repoReleases}/download/v1.1.0-alpha.2/${neoImage}`);
  assert.equal(neoRel.firstInstall.primary.downloadUrl, `${repoReleases}/download/v1.1.0-alpha.2/${neoStockImage}`);
  assert.equal(neoRel.primary.checksumUrl, `${repoReleases}/download/v1.1.0-alpha.2/SHA256SUMS`);

  const mini512Rel = window[releasesApiName].get('echo-mini-512');
  assert.equal(mini512Rel.primary.releaseUrl, `${repoReleases}/tag/v1.1.0-alpha.1`);
  assert.equal(mini512Rel.primary.downloadUrl, `${repoReleases}/download/v1.1.0-alpha.1/${mini512Image}`);
  const mini8gbRel = window[releasesApiName].get('echo-mini-8gb');
  assert.equal(mini8gbRel.primary.downloadUrl, `${repoReleases}/download/v1.1.0-alpha.1/${mini8gbImage}`);
});

test('local alpha preview overrides cached releases without enabling unpublished links', () => {
  const configEnv = {};
  runInNewContext(configSource, configEnv);
  const config = configEnv[configGlobalName];
  const target = config.targets['fosi-neo'];
  // The raw config pins releases by track; site.js derives target.upcoming.
  const tag = 'v' + config.tracks[Object.keys(target.releases).at(-1)].upcoming.targetVersion;
  target.releases.prerelease = { tag, assetName: neoImage, previewOnly: true, checksumName: null };
  config.githubApiReleasesUrl = '';
  const session = new Map([[`${brand}.githubReleases.v1`, JSON.stringify({ ts: Date.now(), releases: [] })]]);
  const { document, env, window } = bootSite({
    href: 'http://localhost/install.html', customConfig: config, session,
    buildDom(body) {
      for (const id of ['echo', 'fosi-neo']) {
        body.append(new FakeElement('article', { class: 'download-card', 'data-player-release-box': id }));
      }
    },
  });
  assert.equal(window[releasesApiName].get('fosi-neo').primary, null);
  runInNewContext(readFileSync(new URL('../tools/site_alpha_preview.js', import.meta.url), 'utf8'), env);
  assert.equal(window[releasesApiName].get('fosi-neo').primary.tag, tag);
  const neo = document.querySelector('[data-player-release-box="fosi-neo"]');
  assert.match(neo.collectText(), /Alpha downloads are disabled/);
  assert.equal(neo.querySelectorAll('[data-local-preview]').length, 1);
  assert.ok(neo.querySelector('a[aria-disabled="true"]'));
  const urls = document.querySelectorAll('a[href]').map(a => a.getAttribute('href'));
  assert.ok(urls.every(url => !url.includes(tag)));
  assert.ok(urls.some(url => url.endsWith('/' + config.targets.echo.releases.stable.assetName)));
});

test('warm sessionStorage release cache does not resurrect removed assets from manifest fallback', () => {
  const session = new Map([
    [
      `${brand}.githubReleases.v1`,
      JSON.stringify({
        ts: Date.now(),
        releases: [
          {
            tag_name: 'v1.1.0-alpha.1',
            prerelease: true,
            draft: false,
            html_url: `${repoReleases}/tag/v1.1.0-alpha.1`,
            assets: [
              { name: neoImage, browser_download_url: `${repoReleases}/download/v1.1.0-alpha.1/${neoImage}` },
            ],
          },
        ],
      }),
    ],
  ]);

  const { window } = bootSite({
    href: `${siteOrigin}/install.html`,
    session,
    buildDom(body) {
      body.append(new FakeElement('article', { 'data-player-release-box': 'echo' }));
      body.append(new FakeElement('article', { 'data-player-release-box': 'fosi-neo' }));
    },
  });

  // ECHO was absent from the warm live cache, so it must NOT resurrect v1.0.0 from static manifest fallback.
  assert.equal(window[releasesApiName].get('echo').primary, null);
  assert.equal(window[releasesApiName].get('echo').status, 'upcoming');
  assert.equal(window[releasesApiName].get('fosi-neo').primary.tag, 'v1.1.0-alpha.1');
});

test('scoped routes navigate from docs guide choices and install picker without writing redundant ?player=', () => {
  let guideLinks;
  const docs = bootSite({
    href: `${siteOrigin}/echo/docs.html`,
    buildDom(body) {
      body.setAttribute('data-default-player', 'echo');
      const main = new FakeElement('main', { 'data-player-guide': 'echo' });
      guideLinks = ['echo', 'echo-mini', 'fosi-neo'].map((id) => {
        const link = new FakeElement('a', { href: `docs.html?player=${id}`, 'data-guide-player': id });
        main.append(link);
        return link;
      });
      body.append(main);
    },
  });
  guideLinks[0].click();
  assert.deepEqual(docs.replacedUrls, []);
  assert.deepEqual(docs.navigations, []);
  guideLinks[2].click();
  assert.deepEqual(docs.replacedUrls, []);
  assert.deepEqual(docs.navigations, [`${siteOrigin}/fosi-dap-neo/docs.html`]);

  let pickerLinks;
  const install = bootSite({
    href: `${siteOrigin}/echo/install.html`,
    buildDom(body) {
      body.setAttribute('data-default-player', 'echo');
      const picker = new FakeElement('nav', { class: 'player-picker' });
      pickerLinks = ['echo', 'echo-mini-512', 'echo-mini-8gb', 'fosi-neo'].map((id) => {
        const link = new FakeElement('a', { href: `#${id}` });
        picker.append(link);
        return link;
      });
      const guides = ['echo', 'echo-mini-512', 'echo-mini-8gb', 'fosi-neo'].map((id) =>
        new FakeElement('section', { class: 'model-guide', id }),
      );
      body.append(picker, ...guides);
    },
  });
  const evt = pickerLinks[2].click();
  assert.equal(evt.defaultPrevented, true);
  assert.deepEqual(install.replacedUrls, []);
  assert.deepEqual(install.navigations, [`${siteOrigin}/echo-mini/install.html#echo-mini-8gb`]);
});

test('switching player on a scoped comparison route navigates without rewriting the current history entry', () => {
  const href = `${siteOrigin}/echo/comparison.html?compare=echo&show=stock,podium&weight=audio#codecs`;
  const { document, window, dispatched, navigations, replacedUrls, env } = bootSite({
    href,
    buildDom(body) {
      body.setAttribute('data-default-player', 'echo');
    },
  });
  // Stand-in for comparison.js, which rewrites ?compare= for the new player's preset on every player change.
  document.addEventListener(playerChangeEvent, (event) => {
    const url = new URL(env.location.href);
    url.searchParams.set('compare', event.detail.player);
    env.history.replaceState(null, '', url.pathname + url.search + url.hash);
  });
  const selectionEvents = dispatched.length;
  window[playerApiName].set('fosi-neo', { navigate: true });
  assert.deepEqual(replacedUrls, []);
  assert.equal(env.location.href, href);
  assert.equal(dispatched.slice(selectionEvents).some(({ type }) => type === playerChangeEvent), false);
  assert.deepEqual(navigations, [`${siteOrigin}/fosi-dap-neo/comparison.html?weight=audio#codecs`]);

  // Choosing the route's own player stays on the page and still notifies page scripts.
  window[playerApiName].set('echo', { navigate: true });
  assert.equal(dispatched.at(-1).type, playerChangeEvent);
  assert.equal(navigations.length, 1);
});

test('modified and non-primary clicks on player links leave the current tab alone', () => {
  let links;
  const { window, navigations, replacedUrls, storage } = bootSite({
    href: `${siteOrigin}/echo/comparison.html`,
    buildDom(body) {
      body.setAttribute('data-default-player', 'echo');
      const switcher = new FakeElement('nav', { 'data-player-switcher': '' });
      links = ['echo', 'fosi-neo'].map((id) => {
        const link = new FakeElement('a', { href: `/${id}/comparison.html`, 'data-player-choice': id });
        switcher.append(link);
        return link;
      });
      body.append(switcher);
    },
  });
  const savedSelection = [...storage];
  for (const modifier of [{ metaKey: true }, { ctrlKey: true }, { shiftKey: true }, { altKey: true }, { button: 1 }]) {
    const evt = links[1].click(modifier);
    assert.equal(evt.defaultPrevented, false, JSON.stringify(modifier));
    assert.equal(window[playerApiName].get(), 'echo', JSON.stringify(modifier));
  }
  assert.deepEqual(navigations, []);
  assert.deepEqual(replacedUrls, []);
  assert.deepEqual([...storage], savedSelection);
  const evt = links[1].click();
  assert.equal(evt.defaultPrevented, true);
  assert.deepEqual(navigations, [`${siteOrigin}/fosi-dap-neo/comparison.html`]);
});

test('the MINI card remembers the storage variant and never mixes its setup and shopping panels', () => {
  const storage = new Map();
  function catalog(url) {
    const select = new FakeElement('select', { id: 'mini-storage' });
    const small = new FakeElement('div', { 'data-storage-panel': 'echo-mini-512' });
    const large = new FakeElement('div', { 'data-storage-panel': 'echo-mini-8gb' });
    select.value = 'echo-mini-512';
    const { window } = bootSite({
      href: siteOrigin + url, storage,
      buildDom(body) {
        const label = new FakeElement('label', { hidden: '' });
        label.append(select);
        body.append(label, small, large);
      },
    });
    return { api: window[playerApiName], select, small, large };
  }
  const first = catalog('/players.html#echo-mini-512');
  assert.equal(first.large.hidden, true);
  assert.equal(first.select.parentElement.hidden, false);
  first.select.value = 'echo-mini-8gb';
  first.select.dispatch('change');
  assert.equal(first.api.getTarget(), 'echo-mini-8gb');
  assert.equal(first.large.hidden, false);
  assert.equal(first.small.hidden, true);
  const again = catalog('/players.html');
  assert.equal(again.select.value, 'echo-mini-8gb');
  assert.equal(again.small.hidden, true);
  const specific = catalog('/players.html#echo-mini-512');
  assert.equal(specific.small.hidden, false);
  assert.equal(specific.large.hidden, true);
  const shared = catalog('/players.html?player=echo-mini#echo-mini-8gb');
  assert.equal(shared.select.value, 'echo-mini-8gb');
  assert.equal(shared.small.hidden, true);
});

test('site.js derives the same release aliases from tracks as the Python loader', () => {
  const expected = JSON.parse(execFileSync('python3', ['-B', '-c', `
from publish_site import SITE, load_players_config
import json, sys
json.dump(load_players_config((SITE / 'players-config.js').read_bytes()), sys.stdout)
`], { cwd: new URL('../tools/', import.meta.url), encoding: 'utf8' }));
  for (const options of [{}, { loadConfig: false }]) {
    const { window } = bootSite({ ...options, buildDom() {} });
    const config = JSON.parse(JSON.stringify(window[releasesApiName].config));
    assert.deepEqual(config, expected);
    assert.equal(config.players.find(player => player.id === 'echo').releaseTrack, 'stable');
    assert.equal(config.targets['fosi-neo'].upcoming.label, 'Early Preview');
  }
});

const trackStorageKey = `${brand}.track`;

const previewItemName = 'Hold Back';
function guideWithTracks(body, nodes) {
  const main = new FakeElement('main', { 'data-player-guide': 'echo' });
  for (const p of ['echo', 'echo-mini', 'fosi-neo']) {
    main.append(new FakeElement('a', { href: `docs.html?player=${p}`, 'data-guide-player': p }));
  }
  nodes.added = new FakeElement('div', { 'data-guide-since': '1.1', 'data-guide-preview': '' });
  nodes.badge = new FakeElement('span', { class: 'release-badge track-badge', 'data-track-badge': '1.1' });
  nodes.added.append(new FakeElement('dt'), new FakeElement('dd'));
  nodes.added.children[0].append(nodes.badge);
  nodes.added.children[0].textContent = `${previewItemName} `;
  nodes.stable = new FakeElement('span', { 'data-guide-track': '1.0' });
  nodes.preview = new FakeElement('span', { 'data-guide-track': '1.1', hidden: true });
  nodes.echoPreview = new FakeElement('p', { 'data-guide-model': 'echo', 'data-guide-track': '1.1', hidden: true });
  main.append(nodes.added, nodes.stable, nodes.preview, nodes.echoPreview);
  body.append(main);
}

test('the track follows ?track=, then the saved track, then the player default', () => {
  const nodes = {};
  const fromQuery = bootSite({
    href: `${siteOrigin}/docs.html?player=echo&track=1.1`,
    buildDom: body => guideWithTracks(body, nodes),
  });
  assert.equal(fromQuery.window[playerApiName].getTrack(), '1.1');
  assert.equal(fromQuery.document.documentElement.dataset.selectedTrack, '1.1');
  assert.equal(fromQuery.storage.get(trackStorageKey), '1.1');
  assert.equal(nodes.added.hidden, false);
  assert.equal(nodes.added.hasAttribute('data-guide-preview'), false);
  assert.deepEqual([nodes.stable.hidden, nodes.preview.hidden, nodes.echoPreview.hidden], [true, false, false]);

  const saved = bootSite({
    href: `${siteOrigin}/docs.html`,
    storage: new Map([[playerStorageKey, 'echo'], [trackStorageKey, '1.1']]),
    buildDom: body => guideWithTracks(body, {}),
  });
  assert.equal(saved.window[playerApiName].getTrack(), '1.1');
  const savedAndQuery = bootSite({
    href: `${siteOrigin}/docs.html?track=1.0`,
    storage: new Map([[trackStorageKey, '1.1']]),
    buildDom: body => guideWithTracks(body, {}),
  });
  assert.equal(savedAndQuery.window[playerApiName].getTrack(), '1.0');
  assert.equal(savedAndQuery.storage.get(trackStorageKey), '1.0');

  const fresh = {};
  const byDefault = bootSite({ href: `${siteOrigin}/docs.html`, buildDom: body => guideWithTracks(body, fresh) });
  assert.equal(byDefault.window[playerApiName].getTrack(), '1.0');
  assert.equal(byDefault.document.documentElement.dataset.selectedTrack, '1.0');
  assert.equal(byDefault.storage.has(trackStorageKey), false);
  // A newer track's feature stays visible but collapsed, with the track's label.
  assert.equal(fresh.added.hidden, false);
  assert.equal(fresh.added.hasAttribute('data-guide-preview'), true);
  assert.equal(fresh.badge.textContent, 'Early Preview');
  assert.equal(fresh.badge.classList.contains('release-badge--upcoming'), true);
  assert.deepEqual([fresh.stable.hidden, fresh.preview.hidden, fresh.echoPreview.hidden], [false, true, true]);
});

test('a track the player does not offer falls back to its default without replacing the saved choice', async () => {
  const nodes = {};
  const { window, storage } = bootSite({
    href: `${siteOrigin}/docs.html?player=echo-mini&track=1.0`,
    storage: new Map([[trackStorageKey, '1.0']]),
    buildDom: body => guideWithTracks(body, nodes),
  });
  const api = window[playerApiName];
  assert.equal(api.get(), 'echo-mini');
  assert.equal(api.getTrack(), '1.1');
  assert.deepEqual([...api.tracks()], ['1.1']);
  assert.equal(storage.get(trackStorageKey), '1.0');
  // MINI offers no 1.0, so its 1.1 items read as plain content.
  assert.equal(nodes.added.hasAttribute('data-guide-preview'), false);
  assert.equal(nodes.preview.hidden, false);
  assert.equal(nodes.echoPreview.hidden, true);
  assert.equal(api.setTrack('1.0'), '1.1');

  // Changing the player checks the track again; ECHO gets the saved 1.0 back.
  api.set('echo');
  assert.equal(api.getTrack(), '1.0');
  assert.equal(nodes.added.hasAttribute('data-guide-preview'), true);
  assert.equal(nodes.stable.hidden, false);
  api.setTrack('1.1');
  api.set('fosi-neo');
  assert.equal(api.getTrack(), '1.1');
  assert.equal(storage.get(trackStorageKey), '1.1');

  // A published preview replaces the badge's upcoming label.
  api.set('echo');
  api.setTrack('1.0');
  await window[releasesApiName].refresh({
    releases: [{
      tag_name: 'v1.1.0-alpha.1',
      prerelease: true,
      assets: [{ name: neoImage, browser_download_url: `${repoReleases}/download/v1.1.0-alpha.1/${neoImage}` }],
    }],
  });
  assert.equal(nodes.badge.textContent, 'v1.1.0-alpha.1 Preview');
  assert.equal(nodes.badge.classList.contains('release-badge--alpha'), true);
});

test('the header menu offers a track choice only for players with more than one track', () => {
  const { window, document, storage, replacedUrls, dispatched } = bootSite({
    href: `${siteOrigin}/comparison.html?player=echo`,
    buildDom(body) {
      body.append(new FakeElement('header', { class: 'header' }));
    },
  });
  const menu = document.querySelector('.player-funnel');
  const group = menu.querySelector('.player-funnel-tracks');
  const choices = menu.querySelectorAll('[data-track-choice]');
  assert.deepEqual(choices.map(choice => choice.dataset.trackChoice), ['1.0', '1.1']);
  assert.deepEqual(choices.map(choice => choice.collectText()), [`${brandName} 1.0 ${stableTag} Stable`, `${brandName} 1.1 Early Preview`]);
  assert.equal(group.hidden, false);
  assert.deepEqual(choices.map(choice => choice.getAttribute('aria-pressed')), ['true', 'false']);
  // Track choices never join the player options' keyboard cycle.
  assert.equal(menu.querySelectorAll('[data-player-choice]').length, 3);

  menu.open = true;
  choices[1].click();
  assert.equal(menu.open, false);
  assert.equal(menu.querySelector('.player-funnel-trigger').focused, true);
  assert.equal(window[playerApiName].getTrack(), '1.1');
  assert.equal(document.documentElement.dataset.selectedTrack, '1.1');
  assert.equal(storage.get(trackStorageKey), '1.1');
  assert.deepEqual(choices.map(choice => choice.getAttribute('aria-pressed')), ['false', 'true']);
  assert.equal(replacedUrls.at(-1), '/comparison.html?player=echo&track=1.1');
  assert.deepEqual({ ...dispatched.at(-1).detail }, { player: 'echo', target: 'echo', track: '1.1' });

  menu.querySelector('[data-player-choice="echo-mini"]').click();
  assert.equal(group.hidden, true);
  assert.equal(window[playerApiName].getTrack(), '1.1');
  menu.querySelector('[data-player-choice="echo"]').click();
  assert.equal(group.hidden, false);
  choices[0].click();
  assert.equal(replacedUrls.at(-1), '/comparison.html?player=echo');
  assert.equal(storage.get(trackStorageKey), '1.0');
});

test('switching to a player route drops a ?track= that player does not offer', () => {
  const { document, navigations } = bootSite({
    href: `${siteOrigin}/echo/install.html?track=1.0`,
    buildDom(body) {
      body.append(new FakeElement('header', { class: 'header' }));
    },
  });
  document.querySelector('[data-player-choice="fosi-neo"]').click();
  assert.deepEqual(navigations, [`${siteOrigin}/fosi-dap-neo/install.html`]);
});

test('the header Known issues link follows the shown track', () => {
  const { tracks } = runInNewContext(`${configSource}; ${configGlobalName};`, {});
  const link = new FakeElement('a', { 'data-track-link': 'knownIssues', href: tracks['1.0'].knownIssues });
  const { window } = bootSite({
    href: `${siteOrigin}/docs.html?player=echo`,
    buildDom(body) {
      const header = new FakeElement('header', { class: 'header' });
      header.append(link);
      body.append(header);
    },
  });
  const api = window[playerApiName];
  assert.equal(link.getAttribute('href'), tracks['1.0'].knownIssues);
  api.setTrack('1.1');
  assert.equal(link.getAttribute('href'), tracks['1.1'].knownIssues);
  api.setTrack('1.0');
  api.set('fosi-neo');
  assert.equal(link.getAttribute('href'), tracks['1.1'].knownIssues);
});

test('the theme gallery learns the player a visitor chose or the route names, not the site default', () => {
  const boot = (href, storage) => bootSite({
    href: siteOrigin + href,
    storage,
    buildDom(body) { body.append(new FakeElement('header', { class: 'header' })); },
  }).window[playerApiName];
  assert.equal(boot('/themes.html').chosen(), null);
  assert.equal(boot('/themes.html', new Map([[playerStorageKey, 'fosi-neo']])).chosen(), 'fosi-neo');
  const routed = boot('/echo-mini/themes.html');
  assert.equal(routed.chosen(), 'echo-mini');
  assert.equal(routed.getTrack(), '1.1');
});

test('a collapsed newer-track item expands from a button beside its badge', async () => {
  const nodes = {};
  const { window } = bootSite({ href: `${siteOrigin}/docs.html?player=echo`, buildDom: body => guideWithTracks(body, nodes) });
  const api = window[playerApiName];
  const [dt] = nodes.added.children;
  const toggle = dt.querySelector('.guide-preview-toggle');
  assert.equal(dt.children.indexOf(toggle), dt.children.indexOf(nodes.badge) + 1);
  assert.equal(toggle.getAttribute('type'), 'button');
  assert.deepEqual([toggle.hidden, toggle.getAttribute('aria-expanded'), toggle.textContent], [false, 'false', 'Show details']);
  // Its accessible name keeps the visible words and adds the item, and the item collapses only
  // once the button exists, so it reads in full without JavaScript.
  assert.equal(toggle.getAttribute('aria-label'), `Show details for ${previewItemName}`);
  assert.equal(nodes.added.hasAttribute('data-guide-collapsible'), true);
  toggle.click();
  assert.equal(toggle.getAttribute('aria-expanded'), 'true');
  assert.equal(toggle.textContent, 'Hide details');
  assert.equal(toggle.getAttribute('aria-label'), `Hide details for ${previewItemName}`);
  assert.equal(nodes.added.hasAttribute('data-guide-expanded'), true);
  // The open state and the button survive a scope pass and a badge redraw.
  api.set('echo');
  await window[releasesApiName].refresh({ releases: [] });
  assert.equal(nodes.added.hasAttribute('data-guide-expanded'), true);
  assert.equal(dt.querySelectorAll('.guide-preview-toggle').length, 1);
  // On 1.1 the item is plain content, so the button goes away.
  api.setTrack('1.1');
  assert.equal(nodes.added.hasAttribute('data-guide-preview'), false);
  assert.equal(toggle.hidden, true);
  toggle.click();
  assert.equal(nodes.added.hasAttribute('data-guide-expanded'), false);
});

test('the guide offers an in-page switch to the player\'s other track', () => {
  const nodes = {};
  const slot = new FakeElement('p', { class: 'track-switch', 'data-track-switch': '', hidden: true });
  const current = new FakeElement('strong', { 'data-track-switch-current': '' });
  const badge = new FakeElement('span', { class: 'release-badge', 'data-track-switch-badge': '' });
  const choices = new FakeElement('span', { 'data-track-switch-choices': '' });
  slot.append(current, badge, choices);
  const { window, replacedUrls, storage } = bootSite({
    href: `${siteOrigin}/echo/docs.html`,
    buildDom(body) {
      body.append(slot);
      guideWithTracks(body, nodes);
    },
  });
  const api = window[playerApiName];
  assert.equal(slot.hidden, false);
  assert.equal(current.textContent, `${brandName} 1.0`);
  assert.equal(badge.textContent, `${stableTag} Stable`);
  const buttons = () => choices.querySelectorAll('[data-track-switch-choice]');
  assert.deepEqual(buttons().map(btn => btn.textContent), [`Switch to ${brandName} 1.1`]);
  buttons()[0].click();
  assert.equal(api.getTrack(), '1.1');
  assert.equal(storage.get(trackStorageKey), '1.1');
  assert.equal(replacedUrls.at(-1), '/echo/docs.html?track=1.1');
  assert.equal(current.textContent, `${brandName} 1.1`);
  assert.equal(badge.textContent, 'Early Preview');
  assert.equal(nodes.added.hasAttribute('data-guide-preview'), false);
  assert.deepEqual(buttons().map(btn => btn.textContent), [`Switch to ${brandName} 1.0`]);
  assert.equal(buttons()[0].focused, true);
  // MINI and DAP Neo offer one track, so there is nothing to switch.
  api.set('echo-mini');
  assert.equal(slot.hidden, true);
});

test('release calls to action swap to the install link once GitHub publishes a build', async () => {
  const cta = (scope, when, track) => new FakeElement('a', {
    'data-release-cta': scope, 'data-release-when': when, ...(track && { 'data-release-cta-track': track }),
    ...(when === 'available' && { hidden: '' }),
  });
  const neoInstall = cta('fosi-neo', 'available');
  const neoWatch = cta('fosi-neo', 'upcoming');
  const miniWatch = cta('echo-mini', 'upcoming', '1.1');
  const rowWatch = cta('*', 'upcoming', '1.1');
  const stableInstall = cta('echo', 'available', '1.0');
  const { window } = bootSite({ buildDom(body) { body.append(neoInstall, neoWatch, miniWatch, rowWatch, stableInstall); } });
  // The manifest pins ECHO 1.0 only.
  assert.deepEqual([neoInstall, neoWatch, miniWatch, rowWatch, stableInstall].map(el => el.hidden), [true, false, false, false, false]);
  await window[releasesApiName].refresh({ releases: [{ tag_name: 'v1.1.0-alpha.1', assets: [neoImage] }] });
  assert.deepEqual([neoInstall, neoWatch, miniWatch, rowWatch].map(el => el.hidden), [false, true, false, true]);
  assert.equal(window[releasesApiName].hasRelease('echo-mini', '1.1'), false);
});
