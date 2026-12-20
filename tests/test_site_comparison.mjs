import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import { runInNewContext } from 'node:vm';

const source = readFileSync(new URL('../site/comparison.js', import.meta.url), 'utf8');
const identity = JSON.parse(readFileSync(new URL('../firmware/identity.json', import.meta.url), 'utf8'));
const ownName = identity.name;
const own = ownName.toLowerCase();
const configContext = {};
runInNewContext(readFileSync(new URL('../site/players-config.js', import.meta.url), 'utf8'), configContext);
const playersConfig = configContext[`${identity.id}_PLAYERS_CONFIG`];
const profiles = new Map(playersConfig.players.map(player => [player.id, player]));
const html = readFileSync(new URL('../site/comparison.html', import.meta.url), 'utf8');
const pageUrl = html.match(/<link rel="canonical" href="([^"]+)">/)[1];
const decode = (text) => text.replaceAll('&lt;', '<').replaceAll('&gt;', '>').replaceAll('&quot;', '"').replaceAll('&amp;', '&');
const columns = html.slice(html.indexOf('<thead'), html.indexOf('</thead>'));
const players = [...columns.matchAll(/data-player="([a-z0-9]+)">([^<]+)</g)].map(([, id, name]) => ({ id, name: decode(name) }));
const playerName = new Map(players.map(({ id, name }) => [id, name]));
const [echo, mini, neo] = ['echo', 'echo-mini', 'fosi-neo'].map(id => own + '-' + id);
const echoAlpha = echo + '-alpha';
const spec = (key, id) => `[data-player="${id}"][data-${own}-spec="${key}"]`;
const dsdFormat = id => `[data-player="${id}"][data-${own}-format="dsd"]`;
const playerChangeEvent = `${own}:playerchange`;
const shopTag = `tag=${own}-20`;
const escapeRegExp = (text) => text.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');

function optionsOf(id) {
  const select = html.match(new RegExp(`<select id="${id}">(.*?)</select>`, 's'))[1];
  return [...select.matchAll(/<option value="([^"]+)">([^<]+)<\/option>/g)].map(([, value, label]) => ({ value, label: decode(label) }));
}

const presets = optionsOf('comparison-players');
const priorities = optionsOf('comparison-priority');
const copyAction = html.match(/id="comparison-copy-link" aria-label="([^"]+)"/)?.[1];

// The page script reads only these DOM features, so a small stand-in keeps the test dependency-free.
class FakeElement {
  constructor(tag, attributes = {}, children = []) {
    this.localName = tag;
    this.attributes = new Map(Object.entries(attributes));
    this.id = attributes.id ?? '';
    this.hidden = 'hidden' in attributes;
    this.dataset = {};
    for (const [name, value] of Object.entries(attributes)) {
      if (name.startsWith('data-')) this.dataset[name.slice(5)] = value;
    }
    this.className = attributes.class ?? '';
    this.classList = {
      add: (...names) => names.forEach((name) => this.classes.add(name)),
      toggle: (name, force = !this.classes.has(name)) => {
        if (force) this.classes.add(name);
        else this.classes.delete(name);
        return force;
      },
      contains: (name) => this.classes.has(name),
    };
    const properties = new Map();
    this.style = { properties, setProperty: (name, value) => properties.set(name, String(value)) };
    this.childNodes = [];
    this.parentElement = null;
    this.listeners = new Map();
    this.append(...children);
  }

  get className() { return [...this.classes].join(' '); }
  set className(value) { this.classes = new Set(String(value).split(/\s+/).filter(Boolean)); }
  get children() { return this.childNodes.filter((node) => node instanceof FakeElement); }
  get firstChild() { return this.childNodes[0] ?? null; }
  get textContent() { return this.childNodes.map((node) => node.textContent).join(''); }
  set textContent(value) { this.replaceChildren(String(value)); }

  append(...nodes) {
    for (const node of nodes) {
      if (node instanceof FakeElement) {
        node.parentElement = this;
        this.childNodes.push(node);
      } else {
        this.childNodes.push({ textContent: String(node) });
      }
    }
  }

  prepend(node) {
    node.parentElement = this;
    this.childNodes.unshift(node);
  }

  cloneNode(deep) {
    const children = deep ? this.childNodes.map(child => child.cloneNode?.(true) ?? child.textContent) : [];
    const copy = new FakeElement(this.localName, Object.fromEntries(this.attributes), children);
    copy.dataset = { ...this.dataset };
    return copy;
  }

  after(...nodes) {
    const siblings = this.parentElement.childNodes;
    for (const node of nodes) node.parentElement = this.parentElement;
    siblings.splice(siblings.indexOf(this) + 1, 0, ...nodes);
  }

  replaceChildren(...nodes) {
    this.childNodes = [];
    this.append(...nodes);
  }

  setAttribute(name, value) {
    if (name.startsWith('data-')) this.dataset[name.slice(5)] = String(value);
    this.attributes.set(name, String(value));
  }
  getAttribute(name) { return this.attribute(name); }
  hasAttribute(name) { return this.getAttribute(name) !== null; }
  focus() { this.focused = true; }
  select() { this.selected = true; }

  attribute(name) {
    if (name === 'id') return this.id || null;
    if (name.startsWith('data-')) return this.dataset[name.slice(5)] ?? null;
    return this.attributes.get(name) ?? null;
  }

  addEventListener(type, listener) {
    this.listeners.set(type, [...(this.listeners.get(type) ?? []), listener]);
  }

  dispatch(type) {
    return Promise.all((this.listeners.get(type) ?? []).map((listener) => listener({ type, target: this, currentTarget: this })));
  }

  matchesCompound(compound) {
    for (const token of compound.match(/^[a-z][a-z0-9]*|#[\w-]+|\.[\w-]+|\[[^\]]+\]/g)) {
      if (token[0] === '#') {
        if (this.id !== token.slice(1)) return false;
      } else if (token[0] === '.') {
        if (!this.classes.has(token.slice(1))) return false;
      } else if (token[0] === '[') {
        const [, name, operator, expected] = token.match(/^\[([\w-]+)(?:(\$?=)"([^"]*)")?\]$/);
        const actual = this.attribute(name);
        if (actual === null || (operator === '=' && actual !== expected) ||
          (operator === '$=' && !actual.endsWith(expected))) return false;
      } else if (this.localName !== token) {
        return false;
      }
    }
    return true;
  }

  matches(selector) {
    const [last, ...ancestors] = selector.trim().split(/\s+/).reverse();
    if (!this.matchesCompound(last)) return false;
    let node = this.parentElement;
    for (const compound of ancestors) {
      while (node && !node.matchesCompound(compound)) node = node.parentElement;
      if (!node) return false;
      node = node.parentElement;
    }
    return true;
  }

  querySelectorAll(selector) {
    const found = [];
    const visit = (element) => {
      for (const child of element.children) {
        if (child.matches(selector)) found.push(child);
        visit(child);
      }
    };
    visit(this);
    return found;
  }

  querySelector(selector) { return this.querySelectorAll(selector)[0] ?? null; }

  closest(selector) {
    for (let node = this; node; node = node.parentElement) if (node.matches(selector)) return node;
    return null;
  }
}

class FakeOption extends FakeElement {
  constructor(text, value) {
    super('option', {}, [text]);
    this.value = value;
    this.disabled = false;
  }
}

class FakeSelect extends FakeElement {
  constructor(id, options) {
    super('select', { id }, options.map(({ value, label }) => new FakeOption(label, value)));
    this.selectedIndex = 0;
  }

  get options() { return this.children.filter((child) => child.localName === 'option'); }
  get value() { return this.options[this.selectedIndex]?.value ?? ''; }
  set value(value) { this.selectedIndex = this.options.findIndex((option) => option.value === value); }
  add(option) { this.append(option); }
}

const element = (tag, attributes, children) => new FakeElement(tag, attributes, children);

// Library and audio rows give HiBy R1 and Tangara a lead in one category each.
const scoredRows = [
  { group: 'library', score: (id) => id === 'hiby' ? 4 : 1 },
  { group: 'audio', score: (id) => id === 'tangara' ? 4 : 1 },
];

function matrix(label, rows) {
  const headings = players.map(({ id, name }) => element('th', { scope: 'col', 'data-player': id }, [name, element('small', {}, ['release'])]));
  const bodies = rows.map(({ group, score }) => element('tbody', group ? { 'data-group': group } : {}, [
    element('tr', { class: 'comparison-category' }, [element('th', { scope: 'rowgroup', colspan: String(players.length + 1) }, [group ?? 'Files'])]),
    element('tr', {}, [
      element('th', { scope: 'row' }, ['Feature']),
      ...players.map(({ id }) => element('td', { 'data-player': id, ...(score && { 'data-score': String(score(id)) }) }, ['Details'])),
    ]),
  ]));
  return element('div', { class: 'comparison-frame comparison-wide', tabindex: '0' }, [
    element('table', { class: 'comparison-table', 'aria-label': label }, [
      element('thead', {}, [element('tr', {}, [element('th', { scope: 'col' }, ['Feature']), ...headings])]),
      ...bodies,
    ]),
  ]);
}

const workingClipboard = () => ({ writes: [], writeText(text) { this.writes.push(text); return Promise.resolve(); } });

function load(address, { restoredWeight, stored, clipboard = workingClipboard(), config = playersConfig, released = new Set() } = {}) {
  const priority = new FakeSelect('comparison-priority', priorities);
  const selectionListeners = new Map();
  const playerChanges = [];
  const playerNavigation = [];
  // Browsers can restore a form value on reload before the page script runs.
  if (restoredWeight) priority.value = restoredWeight;
  const root = element('main', {}, [
    element('section', { id: 'feature-matrix' }, [
      element('div', { class: 'comparison-controls', hidden: '' }, [
        element('label', { class: 'comparison-differences' }, [element('input', { type: 'checkbox' })]),
        element('label', { for: 'comparison-players' }, ['Preset ', new FakeSelect('comparison-players', presets)]),
        element('label', { for: 'comparison-priority' }, ['Weight by ', priority]),
        element('div', { class: 'comparison-share' }, [
          element('button', { class: 'copy-button', type: 'button', id: 'comparison-copy-link', 'aria-label': copyAction }, [
            element('span', {}, ['Copy link']),
          ]),
          element('input', { class: 'comparison-link', id: 'comparison-link', type: 'url', readonly: '', hidden: '' }),
          element('p', { class: 'copy-status', id: 'comparison-copy-link-status', role: 'status', 'aria-live': 'polite' }),
        ]),
      ]),
      element('div', { class: 'comparison-ranking', hidden: '' }, [
        element('ol'), element('p', { class: 'comparison-score-summary' }),
      ]),
      matrix('Feature comparison', scoredRows),
    ]),
    element('section', { id: 'codecs' }, [
      element('div', { class: 'comparison-controls', hidden: '' }, [
        element('label', { class: 'comparison-differences' }, [element('input', { type: 'checkbox' })]),
        element('label', { for: 'format-players' }, ['Preset ', new FakeSelect('format-players', presets)]),
      ]),
      matrix('Codec comparison', [{}]),
    ]),
  ]);
  if (address.includes('matrix-fixture')) {
    const body = root.querySelector('tbody');
    const ownCell = body.querySelector(`td[data-player="${own}"]`);
    const stock = body.querySelector('td[data-player="stock"]');
    ownCell.dataset.score = stock.dataset.score = '4';
    ownCell.dataset[`${own}-spec`] = 'jacks';
    ownCell.replaceChildren(element('span'), element('details', {}, [
      element('summary', {}, [element('span', {}, ['3.5 mm single-ended · 4.4 mm balanced'])]),
    ]));
    const price = element('td', { 'data-player': own, [`data-${own}-spec`]: 'price' }, [
      element('span'), element('details', {}, [element('summary', {}, ['4 GB $71.74 · 8 GB $73.63'])]),
      element('a', { class: 'comparison-price-link', href: `https://www.amazon.com/dp/B0GK61Y1FD?${shopTag}` }),
    ]);
    body.append(element('tr', { id: 'player-price-row' }, [
      price, element('td', { 'data-player': 'mini' }, [element('summary', {}, ['$65 · 8 GB'])]),
    ]));
    body.append(element('tr', {}, [
      element('td', { 'data-player': own, [`data-${own}-spec`]: 'views' }, [
        element('span'), element('details', {}, [element('summary', {}, ['Themes']), element('a', { href: '/themes.html' })]),
      ]),
    ]));
    for (const [key, score] of [
      ['battery'], ['formats', '3'], ['install'], ['bluetooth', '2'], ['usb-dac', '4'], ['restore', '4'],
      ['playlists'], ['eq'], ['language'], ['headphones'], ['controls'], ['transfers'], ['browse'],
    ]) {
      const markup = html.match(new RegExp(`data-${own}-spec="${key}"[^>]*><span[^>]*>.*?</span><details><summary>(.*?)</summary>`))?.[1];
      assert.ok(markup, `Missing feature summary for ${key}`);
      const label = decode(markup.replace(/^<span class="comparison-score".*?<\/span>/, '').replace(/<[^>]*>/g, ''));
      const shared = decode(markup.match(/<span data-shared>(.*?)<\/span>/)?.[1] || '');
      const title = element('span', {}, [element('span', { 'data-shared': '' }, [shared]), label.slice(shared.length)]);
      const cell = element('td', { 'data-player': own, [`data-${own}-spec`]: key, ...(score && { 'data-score': score }) },
        [element('span'), element('details', {}, [element('summary', {}, [title])])]);
      const peers = key === 'bluetooth' ? players.filter(({ id }) => id !== own).map(({ id }) =>
        element('td', { 'data-player': id, 'data-score': '2' })) : [];
      body.append(element('tr', {}, [cell, ...peers]));
    }
    const codecs = root.querySelector('#codecs tbody');
    for (const key of ['dsd', 'qoa', 'm3u', 'usb-dac', 'bluetooth', 'bluetooth-in']) {
      const markup = html.match(new RegExp(`data-${own}-format="${key}"><span[^>]*>.*?</span>(.*?)</td>`))?.[1];
      assert.ok(markup, `Missing codec entry for ${key}`);
      const [prefix, variant] = markup.split('<span data-variant>');
      const cell = element('td', { 'data-player': own, [`data-${own}-format`]: key },
        [element('span'), decode(prefix), element('span', { 'data-variant': '' }, [decode(variant?.split('</span>')[0] || '')])]);
      codecs.append(element('tr', {}, [cell]));
    }
  }
  const document = {
    addEventListener: (event, handler) => selectionListeners.set(event, handler),
    querySelector: (selector) => root.querySelector(selector),
    querySelectorAll: (selector) => root.querySelectorAll(selector),
    createElement: (tag) => new FakeElement(tag),
  };
  const location = new URL(address, pageUrl);
  const writes = [];
  const history = {
    state: { scroll: 'kept' },
    replaceState(state, title, url) {
      writes.push({ state, title, url: String(url) });
      location.href = new URL(url, location.href).href;
    },
  };
  const timers = [];
  const setTimeout = (callback, delay) => timers.push({ callback, delay, cleared: false });
  const clearTimeout = (id) => { if (timers[id - 1]) timers[id - 1].cleared = true; };
  const navigator = clipboard ? { clipboard } : {};
  runInNewContext(source, {
    document, location, history, navigator, localStorage: { getItem: () => stored }, setTimeout, clearTimeout, Option: FakeOption, URL, URLSearchParams,
    // Which player and track pairs GitHub has a release for, as site.js hasRelease reports them.
    [`${own}Releases`]: { hasRelease: (player, track) => released.has(`${player} ${track}`), get: () => null },
    [`${own}Player`]: {
      config,
      getProfile: player => config.players.find(profile => profile.id === player),
      // Mirrors site.js: a switch that leaves a player route navigates before page scripts hear of it
      // and drops the old model's selection, so the current history entry is never rewritten.
      set(player, { navigate } = {}) {
        playerChanges.push(player);
        const url = new URL(location);
        const route = [...profiles.values()].find(profile => url.pathname.startsWith(`/${profile.slug}/`));
        if (navigate && route && route.slug !== profiles.get(player).slug) {
          url.pathname = `/${profiles.get(player).slug}/comparison.html`;
          for (const key of ['player', 'compare', 'show']) url.searchParams.delete(key);
          playerNavigation.push(url.href);
          return;
        }
        selectionListeners.get(playerChangeEvent)?.({ detail: { player } });
      },
    },
  });

  const byId = (id) => root.querySelector('#' + id);
  const pickers = () => root.querySelectorAll('.comparison-picker');
  return {
    location,
    history,
    writes,
    clipboard,
    timers,
    byId,
    playerChanges,
    playerNavigation,
    playerChange: player => selectionListeners.get(playerChangeEvent)?.({ detail: { player } }),
    releasesUpdated: () => selectionListeners.get(`${own}:releases-updated`)?.({}),
    query: selector => root.querySelector(selector),
    queryAll: selector => root.querySelectorAll(selector),
    copyState: () => ({
      label: byId('comparison-copy-link').textContent,
      action: byId('comparison-copy-link').getAttribute('aria-label'),
      status: byId('comparison-copy-link-status').textContent,
      field: byId('comparison-link').hidden ? null : byId('comparison-link').value,
    }),
    copyLink: () => byId('comparison-copy-link').dispatch('click'),
    address: () => location.href.slice(pageUrl.length),
    value: (id) => byId(id).value,
    visible: (index = 0) => root.querySelectorAll('.comparison-table')[index]
      .querySelectorAll('thead [data-player]').filter((cell) => !cell.hidden).map((cell) => cell.dataset.player),
    checked: (index = 0) => pickers()[index].querySelectorAll('input').filter((input) => input.checked).map((input) => input.value),
    ranking: () => root.querySelector('.comparison-ranking ol').children.map((entry) => entry.children[0].textContent),
    revealed: () => [...root.querySelectorAll('.comparison-controls'), root.querySelector('.comparison-ranking')].every((part) => !part.hidden),
    choose(id, value) {
      const select = byId(id);
      select.value = value;
      select.dispatch('change');
    },
    toggle(player, index = 0) {
      const input = pickers()[index].querySelectorAll('input').find((candidate) => candidate.value === player);
      input.checked = !input.checked;
      input.dispatch('change');
    },
  };
}

function snapshot(view) {
  return {
    visible: [view.visible(0), view.visible(1)],
    checked: [view.checked(0), view.checked(1)],
    ranking: view.ranking(),
    selects: ['comparison-players', 'format-players', 'comparison-priority'].map(view.value),
  };
}

test('the page markup still offers the presets, priorities and setups these links name', () => {
  assert.ok(players.length > 8);
  for (const id of [own, 'stock', 'podium', 'hiby', 'tangara', 'y1rock', 'f20']) assert.ok(playerName.has(id), id);
  assert.deepEqual(optionsOf('format-players'), presets);
  assert.doesNotMatch(html, new RegExp(`id="comparison-${own}-player"`));
  assert.ok(presets.some(option => option.value === own));
  assert.doesNotMatch(html, /Stock releases checked/);
  assert.match(html, new RegExp(`data-${own}-spec="battery"`));
  assert.match(html, new RegExp(`data-${own}-spec="usb-dac"`));
  for (const value of ['firmware', 'echo', 'rockbox', 'all']) assert.ok(presets.some((option) => option.value === value), value);
  assert.equal(priorities[0].value, 'even');
  assert.equal(copyAction, 'Copy link to this comparison');
  assert.match(html, /<button class="copy-button" type="button" id="comparison-copy-link"[^>]*><svg [^>]*aria-hidden="true">.*?<\/svg><span>Copy link<\/span><\/button>/);
  assert.match(html, /<input class="comparison-link" id="comparison-link" type="url" aria-label="[^"]+" readonly hidden>/);
  assert.match(html, /<p class="copy-status" id="comparison-copy-link-status" role="status" aria-live="polite"><\/p>/);
  for (const { group } of scoredRows) assert.ok(priorities.some((option) => option.value === group), group);
});

test('both comparisons start with visible checkbox pills for every player and firmware', () => {
  const view = load('?player=echo-mini&compare=mini');
  const controls = view.queryAll('.comparison-controls');
  assert.equal(controls.length, 2);
  const ids = new Set();
  for (const control of controls) {
    const picker = control.querySelector('.comparison-picker');
    assert.equal(control.firstChild, picker);
    assert.equal(picker.localName, 'fieldset');
    assert.equal(picker.querySelector('details'), null);
    const inputs = picker.querySelectorAll('input');
    assert.deepEqual(inputs.map(input => input.value), [echo, echoAlpha, mini, neo, ...players.slice(1).map(player => player.id)]);
    for (const input of inputs) {
      assert.equal(input.type, 'checkbox');
      assert.equal(input.parentElement.htmlFor, input.id);
      assert.ok(!ids.has(input.id));
      ids.add(input.id);
    }
    for (const profile of profiles.values()) {
      const label = inputs.find(input => input.value === own + '-' + profile.id).parentElement;
      assert.equal(label.textContent, ownName + ' · ' + profile.shortName);
      assert.equal(label.querySelector('small').getAttribute('data-setup-version'), profile.id);
    }
    assert.equal(inputs[1].parentElement.querySelector('small').getAttribute('data-setup-version'), 'echo-alpha');
    for (const input of inputs.filter(({ value }) => ['stock', 'mini', 'fosi'].includes(value))) {
      assert.match(input.parentElement.textContent, /\(stock\)/);
    }
  }
});

test('a different build alongside a model’s stock and community options stays a custom selection', async () => {
  const view = load('?player=echo-mini&compare=mini');
  await view.query('.comparison-clear').dispatch('click');
  for (const player of [mini, 'stock', 'podium']) view.toggle(player);
  assert.equal(view.value('comparison-players'), 'custom');
  assert.equal(view.value('format-players'), 'custom');
  assert.equal(view.location.searchParams.has('compare'), false);
  assert.deepEqual(load(view.location.href).checked(), [mini, 'stock', 'podium']);
  view.choose('format-players', 'echo');
  assert.deepEqual(view.visible(), [echo, 'stock', 'podium']);
});

test('start fresh or compare all three builds from either picker without switching the site player', async () => {
  const view = load('/echo-mini/comparison.html?compare=mini#codecs');
  await view.query('#codecs .comparison-builds').dispatch('click');
  assert.deepEqual(view.checked(), [echo, mini, neo]);
  assert.equal(view.location.searchParams.get('compare'), own);
  view.toggle(mini, 1);
  assert.deepEqual(view.checked(), [echo, neo]);
  assert.ok(view.queryAll('.comparison-picker input').every(input => !input.disabled));
  await view.query('#feature-matrix .comparison-clear').dispatch('click');
  assert.deepEqual(view.checked(1), []);
  assert.ok(view.queryAll('.comparison-frame').every(frame => frame.hidden));
  assert.ok(view.query('.comparison-ranking').hidden);
  assert.ok(view.byId('comparison-copy-link').disabled);
  view.toggle('fosi');
  assert.deepEqual(view.checked(1), ['fosi']);
  assert.deepEqual(load(view.location.href).checked(), ['fosi']);
  view.toggle(neo, 1);
  assert.deepEqual(view.visible(), [neo, 'fosi']);
  assert.deepEqual(view.visible(1), view.checked());
  assert.ok(view.queryAll('.comparison-frame').every(frame => !frame.hidden));
  assert.ok(view.revealed());
  assert.equal(view.byId('comparison-copy-link').disabled, false);
  view.toggle(neo);
  view.toggle('hiby');
  assert.deepEqual(view.visible(), ['hiby', 'fosi']);
  assert.deepEqual(view.playerNavigation, []);
  assert.deepEqual(view.playerChanges, []);
  await view.copyLink();
  assert.deepEqual(snapshot(load(view.clipboard.writes[0])), snapshot(view));
});

test('the default view leaves the address alone until a selection is made', () => {
  const view = load('#codecs');
  assert.ok(view.revealed());
  assert.deepEqual(view.writes, []);
  assert.deepEqual(snapshot(view).selects, ['firmware', 'firmware', 'even']);
  assert.deepEqual(view.visible(0), view.visible(1));
  assert.deepEqual(view.checked(0), view.visible(0));
  view.choose('comparison-players', 'echo');
  view.choose('comparison-priority', 'audio');
  view.choose('comparison-priority', 'even');
  view.choose('format-players', 'firmware');
  assert.equal(view.location.href, pageUrl + '?player=echo&compare=firmware#codecs');
});

test('each change replaces the address with a readable link and keeps the fragment', () => {
  const view = load('?ref=maker#codecs');
  view.choose('comparison-players', 'echo');
  assert.equal(view.address(), '?ref=maker&player=echo&compare=echo#codecs');
  view.choose('comparison-players', 'echo');
  assert.equal(view.writes.length, 1, 'An unchanged view does not write the address again');
  view.toggle('hiby');
  assert.equal(view.address(), `?ref=maker&player=echo&show=${own},stock,podium,hiby#codecs`);
  view.choose('comparison-priority', 'audio');
  assert.equal(view.address(), `?ref=maker&player=echo&show=${own},stock,podium,hiby&weight=audio#codecs`);
  view.toggle('hiby', 1);
  assert.equal(view.address(), '?ref=maker&player=echo&compare=echo&weight=audio#codecs');
  view.location.hash = '#feature-matrix';
  view.choose('format-players', 'all');
  assert.equal(view.address(), '?ref=maker&player=echo&compare=all&weight=audio#feature-matrix');
  view.choose('comparison-priority', 'even');
  view.choose('format-players', 'firmware');
  assert.equal(view.address(), '?ref=maker&player=echo&compare=firmware#feature-matrix');
  assert.equal(view.writes.length, 7);
  for (const write of view.writes) {
    assert.equal(write.state, view.history.state);
    assert.equal(write.title, '');
    assert.doesNotMatch(write.url, /%2C/i);
  }
});

test('a shared link restores the same view before the first render', () => {
  const custom = load('?show=tangara,hiby&weight=audio#codecs');
  assert.ok(custom.revealed());
  assert.deepEqual(custom.writes, []);
  assert.deepEqual(snapshot(custom), {
    visible: [['hiby', 'tangara'], ['hiby', 'tangara']],
    checked: [['hiby', 'tangara'], ['hiby', 'tangara']],
    ranking: [playerName.get('tangara'), playerName.get('hiby')],
    selects: ['custom', 'custom', 'audio'],
  });
  assert.deepEqual(load('?show=hiby,tangara&weight=library').ranking(), [playerName.get('hiby'), playerName.get('tangara')]);
  for (const query of ['?show=hiby%2Ctangara', '?show=hiby+tangara', '?show=hiby,%20tangara,hiby']) {
    assert.deepEqual(load(query).visible(), ['hiby', 'tangara'], query);
  }

  const preset = load('?compare=rockbox');
  assert.deepEqual(preset.visible(), [echo, 'y1rock', 'f20']);
  assert.deepEqual(snapshot(preset).selects, ['rockbox', 'rockbox', 'even']);
  assert.deepEqual(load('?compare=all').visible(), [echo, echoAlpha, mini, neo, ...players.slice(1).map(({ id }) => id)]);

  const original = load('#feature-matrix');
  original.choose('comparison-players', 'rockbox');
  original.toggle('tangara');
  original.choose('comparison-priority', 'session');
  const reopened = load(original.location.href);
  assert.deepEqual(reopened.writes, []);
  assert.deepEqual(snapshot(reopened), snapshot(original));
  assert.equal(reopened.location.hash, '#feature-matrix');
});

test('unknown or invalid values fall back to each control default', () => {
  const defaults = snapshot(load(''));
  for (const query of ['?compare=constructor', '?compare=__proto__', '?compare=toString', '?compare=custom',
    '?compare=', '?compare=Echo', `?show=${own}`, `?show=${own},missing`, '?show=__proto__,constructor',
    '?weight=interface', '?weight=__proto__', '?weight=', '?player=unknown']) {
    const view = load(query + '#codecs', { restoredWeight: 'audio' });
    assert.deepEqual(snapshot(view), defaults, query);
    assert.deepEqual(view.writes, [], query);
    assert.ok(view.revealed(), query);
  }

  const weight = load('?compare=echo&weight=bogus');
  assert.deepEqual(weight.visible(), [echo, 'stock', 'podium']);
  assert.equal(weight.value('comparison-priority'), 'even');
  const preset = load('?compare=bogus&weight=session');
  assert.deepEqual(preset.visible(), defaults.visible[0]);
  assert.equal(preset.value('comparison-priority'), 'session');
  const partial = load(`?show=${own},missing,stock`);
  assert.deepEqual(partial.visible(), [echo, 'stock']);
  assert.equal(partial.value('comparison-players'), 'custom');
  assert.deepEqual(load('?compare=echo&show=missing').visible(), [echo, 'stock', 'podium']);
});

test('a custom list wins over a preset and later writes use the canonical form', () => {
  const both = load('?compare=echo&show=hiby,tangara&player=echo-mini');
  assert.deepEqual(both.visible(), ['hiby', 'tangara']);
  both.choose('comparison-priority', 'audio');
  assert.equal(both.address(), '?player=echo-mini&show=hiby,tangara&weight=audio');

  const named = load(`?show=podium,stock,${own}&weight=bogus`);
  assert.equal(named.value('comparison-players'), 'echo');
  named.choose('comparison-priority', 'library');
  assert.equal(named.address(), '?player=echo&compare=echo&weight=library');
});

test('Copy link copies the current address and resets when the view changes', async () => {
  const view = load('?ref=maker#codecs');
  view.choose('comparison-players', 'echo');
  await view.copyLink();
  assert.deepEqual(view.clipboard.writes, [pageUrl + '?ref=maker&player=echo&compare=echo#codecs']);
  assert.deepEqual(view.copyState(), {
    label: 'Copied', action: 'Copied link to this comparison. Copy again.', status: 'Copied link to this comparison.', field: null,
  });
  const reset = view.timers.at(-1);
  assert.equal(reset.delay, 2500);
  reset.callback();
  const idle = { label: 'Copy link', action: copyAction, status: '', field: null };
  assert.deepEqual(view.copyState(), idle);

  await view.copyLink();
  view.toggle('hiby');
  assert.deepEqual(view.copyState(), idle, 'A new view clears the old confirmation');
  await view.copyLink();
  assert.equal(view.clipboard.writes.at(-1), pageUrl + `?ref=maker&player=echo&show=${own},stock,podium,hiby#codecs`);
  assert.equal(view.writes.length, 2, 'Copying does not change the address');
});

test('without clipboard access the link is shown and selected for copying', async () => {
  const refusing = { writeText: () => Promise.reject(new Error('Denied')) };
  for (const clipboard of [null, refusing]) {
    const view = load('?compare=rockbox&weight=audio', { clipboard });
    await view.copyLink();
    const field = view.byId('comparison-link');
    assert.deepEqual(view.copyState(), {
      label: 'Copy link', action: copyAction, status: 'The link is selected. Copy it to share.',
      field: pageUrl + '?player=echo&compare=rockbox&weight=audio',
    });
    assert.ok(field.focused && field.selected);
    assert.equal(view.timers.at(-1).delay, 8000);
    view.choose('comparison-priority', 'library');
    assert.deepEqual(view.copyState(), { label: 'Copy link', action: copyAction, status: '', field: null });
  }
});

test('shared capabilities stay identical and only different features stand out for the selected builds', async () => {
  const view = load('?matrix-fixture&compare=' + own);
  const feature = (key, id) => view.query(spec(key, id)).querySelector('summary').children.at(-1);
  const codec = (key, id) => view.query(`#codecs td[data-player="${id}"][data-${own}-format="${key}"]`).textContent;
  const changes = (key, id) => feature(key, id).querySelectorAll('.comparison-delta').map(el => el.textContent);
  for (const id of [echo, mini, neo]) {
    assert.match(feature('playlists', id).textContent, /C60\/C90.*M3U.*Favorite Tracks/);
    assert.match(feature('eq', id).textContent, /10-band.*10-filter.*AutoEQ.*8 slots/);
    assert.match(feature('language', id).textContent, /7 built-in languages.*font packs/);
    assert.match(feature('headphones', id).textContent, /4 profiles.*crossfeed.*5 DAC filters/);
    assert.match(codec('dsd', id), /DSD128.*mono DSD256/);
    assert.match(codec('usb-dac', id), /UAC2.*192 kHz.*UAC1/);
    assert.equal(codec('bluetooth-in', id), codec('bluetooth-in', echo));
  }
  for (const id of [mini, neo]) {
    assert.match(feature('playlists', id).textContent, /74\/80 min MixCDs.*M3U8 export/);
    assert.match(feature('eq', id).textContent, /stereo width/i);
    assert.match(codec('qoa', id), /mono and stereo/i);
    assert.match(codec('m3u', id), /export/i);
    assert.doesNotMatch(feature('install', id).textContent, /guided/i);
  }
  assert.match(feature('playlists', echo).textContent, /MixCDs require 1\.1/);
  assert.match(codec('qoa', echo), /1\.1/);
  assert.doesNotMatch(codec('m3u', echo), /export/i);
  assert.match(feature('views', neo).textContent, /Reel-to-reel/);
  assert.doesNotMatch(feature('views', neo).textContent, /cassette/i);
  assert.equal(feature('battery', neo).textContent, feature('battery', echo).textContent);
  assert.equal(feature('usb-dac', neo).textContent, feature('usb-dac', echo).textContent);
  assert.equal(codec('usb-dac', neo), codec('usb-dac', echo));
  assert.equal(feature('bluetooth', mini).textContent, feature('bluetooth', echo).textContent);
  assert.match(codec('bluetooth', neo), /SBC \(experimental\)/);
  assert.deepEqual(changes('jacks', mini), ['4.4 mm balanced']);
  assert.ok(changes('playlists', neo).includes('74/80 min MixCDs'));
  view.toggle(echo);
  assert.deepEqual(changes('playlists', neo), []);
  assert.deepEqual(changes('playlists', echo), []);
  const toggle = view.query('.comparison-differences input');
  toggle.checked = true;
  await toggle.dispatch('change');
  assert.ok(view.query(spec('playlists', mini)).parentElement.hidden);
  assert.equal(view.query(spec('jacks', neo)).parentElement.hidden, false);
  view.toggle(neo);
  view.toggle('stock');
  assert.deepEqual(changes('jacks', mini), []);
});

test('the ECHO version preset compares features on identical hardware and survives sharing', async () => {
  const view = load('?matrix-fixture&compare=echo-versions&differences=1', { stored: 'fosi-neo' });
  assert.deepEqual(view.checked(), [echo, echoAlpha]);
  assert.deepEqual(view.visible(1), [echo, echoAlpha]);
  assert.equal(view.value('format-players'), 'echo-versions');
  const cell = (id, key) => view.query(spec(key, id));
  assert.match(cell(echoAlpha, 'playlists').textContent, /MixCDs.*M3U8 export/);
  assert.match(cell(echoAlpha, 'views').textContent, /480 × 222.*animated themes/);
  assert.match(cell(echoAlpha, 'eq').textContent, /hardware EQ · stereo width/);
  // Without a 1.1 build the install cell offers the releases page and the build guide, not a download.
  const links = () => cell(echoAlpha, 'install').querySelectorAll('.comparison-sources a').map(a => a.getAttribute('href'));
  assert.deepEqual(links(), [playersConfig.releasesUrl, '/build.html']);
  assert.doesNotMatch(cell(echoAlpha, 'install').textContent, /download it/);
  assert.equal(cell(echoAlpha, 'jacks').parentElement.hidden, true);
  assert.equal(cell(echoAlpha, 'playlists').parentElement.hidden, false);
  assert.equal(cell(echoAlpha, 'price').querySelector('.comparison-price-link').getAttribute('href'),
    cell(echo, 'price').querySelector('.comparison-price-link').getAttribute('href'));
  await view.copyLink();
  assert.deepEqual(load(view.clipboard.writes.at(-1)).checked(), [echo, echoAlpha]);
});

test('a track install cell offers its download once the track publishes', () => {
  const released = new Set();
  const view = load('?matrix-fixture&compare=echo-versions', { released });
  const install = () => view.query(spec('install', echoAlpha));
  assert.match(install().textContent, /No ECHO Preview download yet/);
  released.add('echo 1.1');
  view.releasesUpdated();
  assert.deepEqual(install().querySelectorAll('.comparison-sources a').map(a => a.getAttribute('href')), ['/echo/install.html#echo-alpha']);
  assert.match(install().textContent, /download it for USB installation/);
  assert.match(install().querySelector('summary').textContent, /guided Companion install/);
});

test('each player has independent ratings, setup instructions, audio modes and offers', async () => {
  const view = load('?matrix-fixture&player=echo-mini&compare=' + own);
  assert.deepEqual(view.visible(), [echo, mini, neo]);
  assert.deepEqual(view.visible(1), view.visible());
  assert.deepEqual(view.checked(), view.visible());
  assert.deepEqual(view.ranking(), [ownName + ' · ECHO', ownName + ' · ECHO MINI', ownName + ' · DAP Neo']);
  const cell = (id, key) => view.query(spec(key, id));
  assert.deepEqual([echo, mini, neo].map(id => cell(id, 'jacks').dataset.score), ['4', '4', '2']);
  assert.match(cell(neo, 'jacks').querySelector('summary').textContent, /3.5 mm single-ended · no balanced jack/);
  assert.equal(cell(neo, 'jacks').querySelector('.comparison-score').getAttribute('aria-label'), '2 out of 4');
  assert.match(cell(neo, 'battery').textContent, /80% charge target.*USB-powered listening/);
  assert.doesNotMatch(cell(mini, 'battery').textContent, /80%|USB-powered/);
  const neoUsbDac = cell(neo, 'usb-dac');
  assert.equal(neoUsbDac.dataset.score, '4');
  assert.match(neoUsbDac.querySelector('summary').textContent, /UAC2 up to 192 kHz\/32-bit PCM.*hardware EQ/);
  assert.match(neoUsbDac.querySelector('p').textContent, /single CS43198.*Center.*Vol±/);
  assert.equal(neoUsbDac.querySelector('a').getAttribute('href'), '/fosi-dap-neo/docs.html#usb-dac-audio');
  assert.match(cell(neo, 'restore').textContent, /Stock DP3_V162\.IMG copy/);
  assert.match(cell(neo, 'install').textContent, new RegExp(escapeRegExp(identity.fosi_neo.update_file)));
  assert.equal(cell(neo, 'bluetooth').dataset.score, cell(echo, 'bluetooth').dataset.score);
  assert.match(cell(neo, 'bluetooth').textContent, /SBC output \(experimental\).*Center to reconnect/);
  assert.equal(cell(neo, 'bluetooth').querySelector('a').getAttribute('href'), '/fosi-dap-neo/docs.html#usb');
  assert.match(view.query('.comparison-score-summary').textContent, /^6 of 6 /);
  assert.equal(view.query(dsdFormat(neo)).textContent, view.query(dsdFormat(echo)).textContent);
  assert.match(cell(neo, 'formats').textContent, /DoP64 through the 3.5 mm output/);
  assert.match(view.query(dsdFormat(mini)).textContent, /88.2 kHz PCM/);
  assert.match(cell(mini, 'formats').textContent, /88.2 kHz PCM/);
  assert.doesNotMatch(cell(mini, 'formats').textContent, /DoP64/);
  const miniUsbDac = cell(mini, 'usb-dac');
  assert.equal(miniUsbDac.dataset.score, '4');
  assert.match(miniUsbDac.textContent, /media keys.*bypasses software EQ/);
  assert.doesNotMatch(miniUsbDac.textContent, /DSD64|DoP64|hardware EQ/);
  assert.match(cell(mini, 'install').textContent, /512 MB or 8 GB/);
  assert.equal(cell(mini, 'price').querySelector('summary').textContent, '$65 · 8 GB');
  assert.equal(cell(mini, 'price').querySelector('details').querySelector('a').getAttribute('href'), '/players.html#echo-mini');
  assert.equal(cell(echo, 'views').querySelector('a').getAttribute('href'), '/themes.html');
  assert.equal(cell(mini, 'restore').dataset.score, '3');
  assert.equal(cell(mini, 'restore').querySelector('a').getAttribute('href'), '/echo-mini/recovery.html#choose-player');
  assert.match(cell(echo, 'usb-dac').textContent, /hardware EQ/);
  assert.equal(cell(echo, 'bluetooth').dataset.score, '2');
  for (const id of [echo, mini, neo]) {
    const shop = cell(id, 'price').querySelector('.comparison-price-link');
    const profile = profiles.get(id.slice(own.length + 1));
    assert.equal(shop.hidden, false);
    assert.equal(shop.getAttribute('href'), profile.shop.url);
    assert.ok(shop.getAttribute('href').includes(shopTag));
    assert.equal(shop.dataset.shopFor, profile.shop.target);
  }
  const toggle = view.query('.comparison-differences input');
  toggle.checked = true;
  const scores = view.ranking();
  await toggle.dispatch('change');
  assert.deepEqual(view.ranking(), scores);
  assert.ok(view.queryAll('.comparison-differences input').every(input => input.checked));
  assert.equal(cell(echo, 'jacks').parentElement.hidden, false);
  assert.equal(view.queryAll('.comparison-table')[0].querySelectorAll('tbody')[1].hidden, true);
  await view.copyLink();
  assert.ok(view.clipboard.writes.at(-1).includes(`compare=${own}&differences=1`));
  const reopened = load(view.clipboard.writes.at(-1), { stored: 'fosi-neo' });
  assert.deepEqual(snapshot(reopened), snapshot(view));
  assert.ok(reopened.query('.comparison-differences input').checked);
});

test('custom combinations keep independent firmware columns and older links resolve the selected player', async () => {
  const view = load('?matrix-fixture&player=echo-mini&compare=mini#codecs');
  assert.deepEqual(view.visible(), [mini, 'mini', 'echopod', 'recho']);
  view.choose('format-players', own);
  view.toggle(echo);
  view.toggle('stock', 1);
  assert.deepEqual(view.visible(), [mini, neo, 'stock']);
  assert.deepEqual(view.visible(1), view.checked());
  await view.copyLink();
  assert.deepEqual(snapshot(load(view.clipboard.writes[0], { stored: 'echo' })), snapshot(view));
  assert.deepEqual(load('?player=fosi-neo&show=' + own + ',fosi').visible(), [neo, 'fosi']);
  view.choose('comparison-players', 'neo');
  assert.deepEqual(view.playerChanges, ['fosi-neo']);
  assert.equal(view.value('format-players'), 'neo');
  assert.deepEqual(view.visible(), [neo, 'echopod', 'fosi', 'y1']);
  view.playerChange('echo-mini');
  assert.deepEqual(view.visible(), [mini, 'mini', 'echopod', 'recho']);
  assert.equal(view.location.searchParams.get('player'), 'echo-mini');
  assert.equal(view.value('comparison-players'), 'mini');
});

test(`the comparison selects the ${ownName} model from player routes and shared URLs`, () => {
  assert.equal(load('/echo-mini/comparison.html').checked()[0], mini);
  assert.equal(load('/fosi-dap-neo/comparison.html').checked()[0], neo);
  assert.equal(load('?player=fosi-neo').checked()[0], neo);
});

test('choosing a model preset on a player route keeps the current address and opens the new player preset', () => {
  const view = load('/echo/comparison.html?compare=all&weight=audio#codecs');
  const address = view.location.href;
  const writes = view.writes.length;
  view.choose('comparison-players', 'neo');
  assert.equal(view.location.href, address);
  assert.equal(view.writes.length, writes);
  assert.equal(view.playerNavigation.length, 1);
  const next = new URL(view.playerNavigation[0]);
  assert.equal(next.pathname, '/fosi-dap-neo/comparison.html');
  assert.equal(next.searchParams.has('compare'), false);
  assert.equal(next.searchParams.get('weight'), 'audio');
  assert.equal(next.hash, '#codecs');
  assert.deepEqual(load(next.href).visible(), [neo, 'echopod', 'fosi', 'y1']);
});

test('comparison keeps relative source links on file: URLs instead of root-prefixed player routes', () => {
  const view = load('file:///tmp/site/comparison.html?matrix-fixture&player=fosi-neo');
  assert.equal(view.query(`${spec('usb-dac', neo)} a`).getAttribute('href'), 'docs.html#usb-dac-audio');
  assert.equal(view.query(`${spec('restore', neo)} a`).getAttribute('href'), 'recovery.html#fosi-neo');
});

test('model presets from either table change the device and never offer a different storage variant', () => {
  const view = load('?matrix-fixture');
  const offer = id => view.query(spec('price', id)).querySelector('.comparison-price-link');
  view.choose('format-players', 'neo');
  assert.equal(view.checked()[0], neo);
  assert.equal(offer(neo).getAttribute('href'), profiles.get('fosi-neo').shop.url);
  view.choose('comparison-players', 'mini');
  assert.equal(view.checked()[0], mini);
  assert.equal(offer(mini).dataset.shopFor, 'echo-mini-8gb');
  assert.equal(view.query(spec('formats', mini)).dataset.score, '3');
  view.choose('format-players', 'echo');
  assert.equal(offer(echo).hidden, false);
  assert.equal(offer(echo).getAttribute('href'), profiles.get('echo').shop.url);
  assert.match(view.query(spec('formats', echo)).textContent, /DoP64/);
  assert.equal(view.checked()[0], echo);
});

test('shared comparisons override the recipient’s last player even for the default view', async () => {
  for (const group of ['firmware', 'echo', 'neo', 'mini', 'rockbox']) {
    const view = load('#codecs');
    if (group !== 'firmware') view.choose('comparison-players', group);
    await view.copyLink();
    const url = view.clipboard.writes[0];
    const opened = load(url, { stored: 'fosi-neo' });
    assert.equal(opened.location.searchParams.get('player'), view.location.searchParams.get('player') ?? 'echo');
    assert.deepEqual(snapshot(opened), snapshot(view));
    assert.equal(opened.location.hash, '#codecs');
  }
  assert.equal(load('?compare=echo&weight=audio', { stored: 'fosi-neo' }).checked()[0], echo);
  assert.equal(load('?compare=mini', { stored: 'echo' }).checked()[0], mini);
  const explicit = load('/echo/comparison.html?player=fosi-neo&weight=audio#codecs');
  await explicit.copyLink();
  const reopened = load(explicit.clipboard.writes[0]);
  assert.equal(reopened.checked()[0], neo);
  assert.deepEqual(snapshot(reopened), snapshot(explicit));
  const routed = load('/echo/comparison.html?weight=audio#codecs');
  routed.choose('format-players', 'neo');
  assert.match(routed.playerNavigation[0], /fosi-dap-neo\/comparison.html\?weight=audio#codecs/);
});

test('extra track columns come from each player’s tracks in the manifest', () => {
  const others = players.slice(1).map(({ id }) => id);
  assert.deepEqual(load('?compare=all').visible(), [echo, echoAlpha, mini, neo, ...others]);
  const config = JSON.parse(JSON.stringify(playersConfig));
  const profile = config.players.find(({ id }) => id === 'echo');
  profile.tracks = [profile.defaultTrack];
  const view = load('?compare=all', { config });
  assert.deepEqual(view.visible(), [echo, mini, neo, ...others]);
});
