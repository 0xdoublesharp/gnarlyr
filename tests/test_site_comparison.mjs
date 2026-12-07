import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import { runInNewContext } from 'node:vm';

const source = readFileSync(new URL('../site/comparison.js', import.meta.url), 'utf8');
const html = readFileSync(new URL('../site/comparison.html', import.meta.url), 'utf8');
const pageUrl = html.match(/<link rel="canonical" href="([^"]+)">/)[1];
const decode = (text) => text.replaceAll('&lt;', '<').replaceAll('&gt;', '>').replaceAll('&quot;', '"').replaceAll('&amp;', '&');
const columns = html.slice(html.indexOf('<thead'), html.indexOf('</thead>'));
const players = [...columns.matchAll(/data-player="([a-z0-9]+)">([^<]+)</g)].map(([, id, name]) => ({ id, name: decode(name) }));
const playerName = new Map(players.map(({ id, name }) => [id, name]));
const own = JSON.parse(readFileSync(new URL('../firmware/identity.json', import.meta.url), 'utf8')).name.toLowerCase();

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

  replaceChildren(...nodes) {
    this.childNodes = [];
    this.append(...nodes);
  }

  setAttribute(name, value) { this.attributes.set(name, String(value)); }
  getAttribute(name) { return this.attribute(name); }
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

function load(address, { restoredWeight, clipboard = workingClipboard() } = {}) {
  const priority = new FakeSelect('comparison-priority', priorities);
  // Browsers can restore a form value on reload before the page script runs.
  if (restoredWeight) priority.value = restoredWeight;
  const root = element('main', {}, [
    element('section', { id: 'feature-matrix' }, [
      element('div', { class: 'comparison-controls', hidden: '' }, [
        element('label', { for: 'comparison-players' }, ['Compare ', new FakeSelect('comparison-players', presets)]),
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
        element('label', { for: 'format-players' }, ['Compare ', new FakeSelect('format-players', presets)]),
      ]),
      matrix('Codec comparison', [{}]),
    ]),
  ]);
  const document = {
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
    document, location, history, navigator, setTimeout, clearTimeout, Option: FakeOption, URL, URLSearchParams,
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
  for (const value of ['firmware', 'echo', 'rockbox', 'all']) assert.ok(presets.some((option) => option.value === value), value);
  assert.equal(priorities[0].value, 'even');
  assert.equal(copyAction, 'Copy link to this comparison');
  assert.match(html, /<button class="copy-button" type="button" id="comparison-copy-link"[^>]*><svg [^>]*aria-hidden="true">.*?<\/svg><span>Copy link<\/span><\/button>/);
  assert.match(html, /<input class="comparison-link" id="comparison-link" type="url" aria-label="[^"]+" readonly hidden>/);
  assert.match(html, /<p class="copy-status" id="comparison-copy-link-status" role="status" aria-live="polite"><\/p>/);
  for (const { group } of scoredRows) assert.ok(priorities.some((option) => option.value === group), group);
});

test('the default view leaves the address alone and returns to a clean one', () => {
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
  assert.equal(view.location.href, pageUrl + '#codecs');
});

test('each change replaces the address with a readable link and keeps the fragment', () => {
  const view = load('?ref=maker#codecs');
  view.choose('comparison-players', 'echo');
  assert.equal(view.address(), '?ref=maker&compare=echo#codecs');
  view.choose('comparison-players', 'echo');
  assert.equal(view.writes.length, 1, 'An unchanged view does not write the address again');
  view.toggle('hiby');
  assert.equal(view.address(), `?ref=maker&show=${own},stock,podium,hiby#codecs`);
  view.choose('comparison-priority', 'audio');
  assert.equal(view.address(), `?ref=maker&show=${own},stock,podium,hiby&weight=audio#codecs`);
  view.toggle('hiby', 1);
  assert.equal(view.address(), '?ref=maker&compare=echo&weight=audio#codecs');
  view.location.hash = '#feature-matrix';
  view.choose('format-players', 'all');
  assert.equal(view.address(), '?ref=maker&compare=all&weight=audio#feature-matrix');
  view.choose('comparison-priority', 'even');
  view.choose('format-players', 'firmware');
  assert.equal(view.address(), '?ref=maker#feature-matrix');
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
  assert.deepEqual(preset.visible(), [own, 'y1rock', 'f20']);
  assert.deepEqual(snapshot(preset).selects, ['rockbox', 'rockbox', 'even']);
  assert.deepEqual(load('?compare=all').visible(), players.map(({ id }) => id));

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
    '?weight=interface', '?weight=__proto__', '?weight=', '?player=echo-mini']) {
    const view = load(query + '#codecs', { restoredWeight: 'audio' });
    assert.deepEqual(snapshot(view), defaults, query);
    assert.deepEqual(view.writes, [], query);
    assert.ok(view.revealed(), query);
  }

  const weight = load('?compare=echo&weight=bogus');
  assert.deepEqual(weight.visible(), [own, 'stock', 'podium']);
  assert.equal(weight.value('comparison-priority'), 'even');
  const preset = load('?compare=bogus&weight=session');
  assert.deepEqual(preset.visible(), defaults.visible[0]);
  assert.equal(preset.value('comparison-priority'), 'session');
  const partial = load(`?show=${own},missing,stock`);
  assert.deepEqual(partial.visible(), [own, 'stock']);
  assert.equal(partial.value('comparison-players'), 'custom');
  assert.deepEqual(load('?compare=echo&show=missing').visible(), [own, 'stock', 'podium']);
});

test('a custom list wins over a preset and later writes use the canonical form', () => {
  const both = load('?compare=echo&show=hiby,tangara&player=echo-mini');
  assert.deepEqual(both.visible(), ['hiby', 'tangara']);
  both.choose('comparison-priority', 'audio');
  assert.equal(both.address(), '?player=echo-mini&show=hiby,tangara&weight=audio');

  const named = load(`?show=podium,stock,${own}&weight=bogus`);
  assert.equal(named.value('comparison-players'), 'echo');
  named.choose('comparison-priority', 'library');
  assert.equal(named.address(), '?compare=echo&weight=library');
});

test('Copy link copies the current address and resets when the view changes', async () => {
  const view = load('?ref=maker#codecs');
  view.choose('comparison-players', 'echo');
  await view.copyLink();
  assert.deepEqual(view.clipboard.writes, [pageUrl + '?ref=maker&compare=echo#codecs']);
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
  assert.equal(view.clipboard.writes.at(-1), pageUrl + `?ref=maker&show=${own},stock,podium,hiby#codecs`);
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
      field: pageUrl + '?compare=rockbox&weight=audio',
    });
    assert.ok(field.focused && field.selected);
    assert.equal(view.timers.at(-1).delay, 8000);
    view.choose('comparison-priority', 'library');
    assert.deepEqual(view.copyState(), { label: 'Copy link', action: copyAction, status: '', field: null });
  }
});
