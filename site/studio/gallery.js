import { fetchCatalog, fetchManifest, fetchThemeSource } from './catalog.js';
import { encodeTheme } from './gtheme-codec.js';
import { themeDeepLink } from './theme-link.js';

const results = document.getElementById('catalog-themes');
const profiles = document.getElementById('creator-profiles');
const search = document.getElementById('theme-search');
const status = document.getElementById('theme-gallery-status');
const retry = document.getElementById('theme-gallery-retry');
const previewDialog = document.getElementById('theme-preview');
const previewTitle = document.getElementById('theme-preview-title');
const previewScreen = document.getElementById('theme-preview-screen');
const previewOrientation = document.getElementById('theme-preview-orientation');
const previewPlayback = document.getElementById('theme-preview-playback');
const previewMode = document.getElementById('theme-preview-mode');
const previewStage = document.getElementById('theme-preview-stage');
const previewCanvas = previewStage.querySelector('canvas');
const previewStatus = document.getElementById('theme-preview-status');
const previewRetry = document.getElementById('theme-preview-retry');
const cardId = (id) => 'gallery-theme-' + id;
const themeDataset = ({ id, version, creator }) => ({ themeId: id, themeVersion: version ?? '', themeCreator: creator });
let cards = [];
let fromRepository = true;
let currentPreview;

function append(parent, tag, text, attributes = {}) {
  const element = document.createElement(tag);
  for (const [name, value] of Object.entries(attributes)) element.setAttribute(name, value);
  if (text) element.textContent = text;
  parent.append(element);
  return element;
}

function updateResults() {
  const terms = search.value.trim().toLocaleLowerCase().split(/\s+/u).filter(Boolean);
  results.dataset.mode = terms.length ? 'search' : 'browse';
  let visible = 0;
  for (const { card, keywords } of cards) {
    card.hidden = !terms.every((term) => keywords.includes(term));
    if (!card.hidden) visible++;
  }
  const summary = visible ? `${visible} ${visible === 1 ? 'theme' : 'themes'}`
    : cards.length ? 'No themes match your search.' : 'No themes are available.';
  status.textContent = fromRepository ? summary : `Showing the published catalog. ${summary}`;
}

function paintPreview() {
  const screen = previewScreen.value;
  const orientation = previewOrientation.value;
  const mode = previewMode.value;
  previewPlayback.hidden = screen !== 'now_playing';
  if (!currentPreview.model) return;
  const { theme, model, renderer } = currentPreview;
  const label = previewScreen.selectedOptions[0].textContent;
  const playback = previewPlayback.hidden ? '' : `, ${previewMode.selectedOptions[0].textContent}`;
  previewCanvas.setAttribute('aria-label', `${theme.name}, ${label}${playback}, ${orientation} orientation`);
  previewStage.dataset.orientation = orientation;
  renderer.paintEcho(previewCanvas, renderer.renderEcho(model, { screen, orientation, mode, contrast: false }));
  previewStage.hidden = false;
}

async function loadPreview() {
  const request = currentPreview;
  if (!request.model) {
    previewStatus.textContent = 'Loading preview…';
    previewRetry.hidden = true;
    request.pending ??= Promise.all([
      fetchThemeSource(request.theme), import('./echo-renderer.js'),
      import('./echo-font.js').then(({ loadTextSize }) => loadTextSize(22)),
    ]).then(([source, renderer]) => {
      const { reports } = encodeTheme(source);
      const assets = source.assets.map((asset, index) => ({ ...asset, ...reports[index].image }));
      request.model = { ...source, assets };
      request.renderer = renderer;
    }).finally(() => { request.pending = undefined; });
  }
  try {
    await request.pending;
    if (request !== currentPreview || !previewDialog.open) return;
    paintPreview();
    previewStatus.textContent = '';
  } catch {
    if (request !== currentPreview || !previewDialog.open) return;
    previewStatus.textContent = 'Could not load this theme preview.';
    previewRetry.hidden = false;
  }
}

function openPreview(theme) {
  if (currentPreview?.theme !== theme) currentPreview = { theme };
  Object.assign(previewDialog.dataset, themeDataset(theme), { mode: results.dataset.mode });
  previewTitle.textContent = theme.name;
  previewStage.hidden = true;
  previewDialog.showModal();
  void loadPreview();
}

function renderCard(theme, themes, creator) {
  const card = append(results, 'article', '', { id: cardId(theme.id), class: 'download-card theme-gallery-card' });
  Object.assign(card.dataset, themeDataset(theme));
  if (theme.previewUrl) {
    const preview = append(card, 'a', '', {
      href: theme.previewUrl, class: 'screen-image', 'aria-label': `Enlarge ${theme.name} preview`,
    });
    const image = append(preview, 'img', '', {
      alt: `${theme.name} on Gnarlyr`, width: 480, height: 222, loading: 'lazy', decoding: 'async',
    });
    image.addEventListener('error', () => preview.remove(), { once: true });
    image.src = theme.previewUrl;
  }
  append(card, 'h3', theme.name);
  const credit = append(card, 'p', '');
  if (creator) append(credit, 'a', '@' + theme.creator, {
    href: '#creator-' + theme.creator, 'data-theme-action': 'creator',
  });
  else credit.append('@' + theme.creator);
  credit.append(' · ' + [theme.licence, typeof theme.version === 'string' && 'v' + theme.version].filter(Boolean).join(' · '));
  if (typeof theme.tagline === 'string') append(card, 'p', theme.tagline);

  const parent = themes.get(theme.remixedFrom);
  if (parent) {
    const remix = append(append(card, 'p', ''), 'a', `Remix of ${parent.name}`, {
      href: '#' + cardId(parent.id), 'data-theme-action': 'remix-parent',
    });
    Object.assign(remix.dataset, themeDataset(parent));
  }
  const counts = [['download', 'downloads'], ['remix', 'remixes']].flatMap(([singular, plural]) => {
    const count = theme.counts?.[plural];
    return Number.isSafeInteger(count) && count >= 0
      ? [`${count.toLocaleString()} ${count === 1 ? singular : plural}`]
      : [];
  });
  if (counts.length) append(card, 'p', counts.join(' · '));

  const colors = Array.isArray(theme.swatches)
    ? theme.swatches.filter((color) => typeof color === 'string' && /^#[\da-f]{6}$/iu.test(color)).slice(0, 5)
    : [];
  if (colors.length) {
    const row = append(card, 'div', '', { class: 'theme-swatch-row', role: 'img', 'aria-label': `Palette colors ${colors.join(', ')}` });
    for (const color of colors) {
      append(row, 'span', '', { class: 'theme-swatch-chip', title: color }).style.backgroundColor = color;
    }
  }

  const example = document.getElementById(theme.id)?.querySelector('.theme-showcase-head > div');
  if (theme.downloadUrl || theme.manifestUrl || example) {
    const actions = append(card, 'div', '', { class: 'download-actions' });
    if (theme.downloadUrl) append(actions, 'a', 'Download .gtheme ↓', {
      class: 'button', href: theme.downloadUrl, download: '', 'aria-label': `Download ${theme.name} (.gtheme)`,
    });
    if (theme.manifestUrl) {
      const preview = append(actions, 'button', 'Preview screens', {
        type: 'button', class: 'button language-secondary', 'aria-haspopup': 'dialog',
        'data-theme-action': 'preview',
        'aria-label': `Preview ${theme.name} screens`,
      });
      preview.addEventListener('click', () => openPreview(theme));
    }
    if (theme.manifestUrl) append(actions, 'a', 'Remix in Studio →', {
      class: 'text-link', href: 'studio.html?' + new URLSearchParams({ theme: theme.id, ref: theme.creator }),
      'aria-label': `Remix ${theme.name} in Theme Studio`,
    });
    if (example) append(actions, 'a', 'Screenshots ↓', {
      class: 'text-link', href: '#' + theme.id, 'aria-label': `See more ${theme.name} screenshots`,
      'data-theme-action': 'screenshots',
    });
  }
  if (example && theme.manifestUrl) {
    fetchManifest(theme).then(({ manifest }) => {
      const palette = append(append(example, 'div', '', { class: 'download-actions' }), 'a', 'Open palette in Companion', {
        class: 'text-link', href: themeDeepLink(manifest), 'data-theme-action': 'companion',
      });
      Object.assign(palette.dataset, themeDataset(theme));
    }).catch(() => { /* The example remains usable without the palette. */ });
  }
  const keywords = [theme.name, theme.id, theme.creator, creator?.name, theme.tagline, theme.licence]
    .filter((value) => typeof value === 'string').join(' ').toLocaleLowerCase();
  return { card, keywords };
}

async function load() {
  const restoreFocus = document.activeElement === retry;
  retry.hidden = true;
  status.textContent = 'Loading themes…';
  let catalog;
  try {
    catalog = await fetchCatalog();
  } catch {
    status.textContent = 'The theme gallery is unavailable. You can still browse the examples below.';
    retry.hidden = false;
    if (restoreFocus) retry.focus();
    return;
  }

  const themes = new Map(catalog.themes.map((theme) => [theme.id, theme]));
  const creators = new Map(catalog.creators.map((creator) => [creator.handle, creator]));
  fromRepository = catalog.fromRepository;
  cards = catalog.themes.map((theme) => renderCard(theme, themes, creators.get(theme.creator)));
  for (const { handle, name, url } of creators.values()) {
    const profile = append(profiles, 'article', '', { id: 'creator-' + handle });
    append(profile, 'h3', name);
    const credit = append(profile, 'p', '@' + handle);
    if (url) {
      credit.append(' · ');
      append(credit, 'a', 'Creator website ↗', { href: url });
    }
    const list = append(profile, 'ul', '');
    for (const theme of catalog.themes.filter(({ creator }) => creator === handle)) {
      const link = append(append(list, 'li', ''), 'a', theme.name, {
        href: '#' + cardId(theme.id), 'data-theme-action': 'creator-theme',
      });
      Object.assign(link.dataset, themeDataset(theme));
    }
  }
  profiles.parentElement.hidden = !creators.size;
  document.getElementById('theme-gallery-search').hidden = !cards.length;
  updateResults();
  if (restoreFocus && cards.length) search.focus();
  if (/^#(?:gallery-theme|creator)-/u.test(location.hash)) {
    document.getElementById(location.hash.slice(1))?.scrollIntoView();
  }
}

function revealLinkedTheme(event) {
  const link = event.target.closest('a[href^="#gallery-theme-"]');
  if (link && document.getElementById(link.hash.slice(1))?.hidden) {
    search.value = '';
    updateResults();
  }
}

results.addEventListener('click', revealLinkedTheme);
profiles.addEventListener('click', revealLinkedTheme);
search.addEventListener('input', updateResults);
search.addEventListener('change', () => {
  if (results.dataset.mode !== 'search') return;
  const found = cards.some(({ card }) => !card.hidden);
  document.dispatchEvent(new CustomEvent('gnarlyr:theme-gallery-search', {
    detail: { results: found ? 'found' : 'empty' },
  }));
});
retry.addEventListener('click', load);
for (const control of [previewScreen, previewOrientation, previewMode]) control.addEventListener('change', paintPreview);
previewRetry.addEventListener('click', loadPreview);
void load();
