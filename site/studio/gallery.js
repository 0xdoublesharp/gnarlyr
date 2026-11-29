import { fetchCatalog, fetchManifest, fetchThemeSource } from './catalog.js';
import { categories, listingDetails, matchesFilters, paletteColors, sortThemes, uniqueColors } from './gallery-filters.js';
import { encodeTheme } from './gtheme-codec.js';
import { themeDeepLink } from './theme-link.js';

const results = document.getElementById('catalog-themes');
const profiles = document.getElementById('creator-profiles');
const search = document.getElementById('theme-search');
const category = document.getElementById('theme-category');
const tag = document.getElementById('theme-tag');
const sort = document.getElementById('theme-sort');
const clearFilters = document.getElementById('theme-clear-filters');
const colorFilter = document.getElementById('theme-color-filter');
const colorGrid = document.getElementById('theme-colors');
const colorSelection = document.getElementById('theme-color-selection');
const colorHelp = document.getElementById('theme-color-help');
const viewButtons = document.querySelectorAll('[data-theme-view]');
const status = document.getElementById('theme-gallery-status');
const retry = document.getElementById('theme-gallery-retry');
const previewDialog = document.getElementById('theme-preview');
const previewTitle = document.getElementById('theme-preview-title');
const previewDescription = document.getElementById('theme-preview-description');
const previewTags = document.getElementById('theme-preview-tags');
const previewActions = document.getElementById('theme-preview-actions');
const previewCover = document.getElementById('theme-preview-cover');
const previewControls = document.getElementById('theme-preview-controls');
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
let palettes;
const selectedColors = new Set();

function append(parent, tag, text, attributes = {}) {
  const element = document.createElement(tag);
  for (const [name, value] of Object.entries(attributes)) element.setAttribute(name, value);
  if (text) element.textContent = text;
  parent.append(element);
  return element;
}

function updateResults() {
  const terms = search.value.trim().toLocaleLowerCase().split(/\s+/u).filter(Boolean);
  const filtered = Boolean(category.value || tag.value || selectedColors.size);
  results.dataset.mode = terms.length ? 'search' : filtered ? 'filter' : 'browse';
  clearFilters.hidden = !filtered && !terms.length;
  colorSelection.textContent = selectedColors.size ? ` · ${selectedColors.size} selected` : '';
  const filters = { terms, category: category.value, tag: tag.value, selectedColors: [...selectedColors] };
  let visible = 0;
  for (const entry of cards) {
    entry.card.hidden = !matchesFilters(entry, filters);
    if (!entry.card.hidden) visible++;
  }
  const summary = visible ? `${visible} ${visible === 1 ? 'theme' : 'themes'}`
    : cards.length ? 'No themes match these filters.' : 'No themes are available.';
  status.textContent = fromRepository ? summary : `Showing the published catalog. ${summary}`;
}

function resetFilters() {
  search.value = category.value = tag.value = '';
  selectedColors.clear();
  for (const button of colorGrid.children) button.setAttribute('aria-pressed', 'false');
  updateResults();
}

function fillOptions(select, items) {
  for (const [value, label] of items) append(select, 'option', label, { value });
  select.parentElement.hidden = !items.length;
}

function renderColorFilters() {
  const colors = uniqueColors(cards);
  colorHelp.textContent = colors.length ? 'Choose colors to find themes that contain all of them.' : 'No palette colors are available.';
  for (const color of colors) {
    const button = append(colorGrid, 'button', '', {
      type: 'button', class: 'theme-color-swatch', title: color, 'aria-label': `Filter by ${color}`,
      'aria-pressed': 'false', 'aria-controls': 'catalog-themes',
    });
    button.style.setProperty('--swatch', color);
    button.addEventListener('click', () => {
      const pressed = !selectedColors.delete(color);
      if (pressed) selectedColors.add(color);
      button.setAttribute('aria-pressed', String(pressed));
      updateResults();
    });
  }
}

function loadPalettes() {
  palettes ??= Promise.all(cards.map(async (entry) => { entry.colors = await entry.loadColors(); }))
    .then(renderColorFilters);
  return palettes;
}

async function applySort() {
  if (sort.value.startsWith('colors-')) await loadPalettes();
  results.append(...sortThemes(cards, sort.value).map(({ card }) => card));
}

function setView(view) {
  results.dataset.view = view;
  for (const button of viewButtons) button.setAttribute('aria-pressed', String(button.dataset.themeView === view));
  for (const { coverLink } of cards) if (coverLink) coverLink.inert = view === 'collapsed';
}

function renderTags(list, tags) {
  list.replaceChildren();
  list.hidden = !tags.length;
  for (const tag of tags) append(list, 'li', tag);
}

function appendDownload(parent, theme) {
  append(parent, 'a', 'Download .gtheme ↓', {
    class: 'button', href: theme.downloadUrl, download: '', 'aria-label': `Download ${theme.name} (.gtheme)`,
  });
}

function appendRemix(parent, theme) {
  append(parent, 'a', 'Remix in Studio →', {
    class: 'text-link', href: 'studio.html?' + new URLSearchParams({ theme: theme.id, ref: theme.creator }),
    'aria-label': `Remix ${theme.name} in Theme Studio`,
  });
}

function paintPreview() {
  const screen = previewScreen.value;
  const orientation = previewOrientation.value;
  const mode = previewMode.value;
  previewPlayback.hidden = screen !== 'now_playing';
  if (!currentPreview?.model) return;
  const { theme, model, renderer } = currentPreview;
  const label = previewScreen.selectedOptions[0].textContent;
  const playback = previewPlayback.hidden ? '' : `, ${previewMode.selectedOptions[0].textContent}`;
  previewCanvas.setAttribute('aria-label', `${theme.name}, ${label}${playback}, ${orientation} orientation`);
  previewStage.dataset.orientation = orientation;
  renderer.paintEcho(previewCanvas, renderer.renderEcho(model, { screen, orientation, mode, contrast: false }));
  previewStage.hidden = false;
  previewCover.hidden = true;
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
  previewDescription.textContent = typeof theme.tagline === 'string' ? theme.tagline : '';
  previewDescription.hidden = !previewDescription.textContent;
  renderTags(previewTags, listingDetails(theme.id).tags);
  previewActions.replaceChildren();
  if (theme.downloadUrl) {
    append(previewActions, 'a', 'Open in Companion', {
      class: 'button', href: 'gnarlyr://theme?' + new URLSearchParams({ id: theme.id }),
      'data-theme-action': 'companion',
    });
    appendDownload(previewActions, theme);
    append(previewActions, 'a', 'USB install steps', { class: 'text-link', href: '#install-theme' })
      .addEventListener('click', () => previewDialog.close());
  }
  if (theme.manifestUrl) appendRemix(previewActions, theme);
  previewCover.hidden = !theme.previewUrl;
  if (theme.previewUrl) previewCover.src = theme.previewUrl;
  else previewCover.removeAttribute('src');
  previewControls.hidden = !theme.manifestUrl;
  previewStage.hidden = true;
  previewStatus.textContent = '';
  previewRetry.hidden = true;
  previewDialog.showModal();
  if (theme.manifestUrl) void loadPreview();
}

function renderCard(theme, themes, creator) {
  const card = append(results, 'article', '', { id: cardId(theme.id), class: 'download-card theme-gallery-card' });
  Object.assign(card.dataset, themeDataset(theme));
  const cover = append(card, 'div', '', { class: 'theme-card-cover' });
  const open = append(cover, 'button', theme.previewUrl ? '' : theme.name, {
    type: 'button', class: 'theme-cover-open', 'aria-haspopup': 'dialog',
    'aria-label': `Open ${theme.name}`, 'data-theme-action': 'details',
  });
  open.addEventListener('click', () => openPreview(theme));
  let coverLink;
  if (theme.previewUrl) {
    coverLink = append(cover, 'a', '', {
      href: theme.previewUrl, class: 'screen-image', 'aria-label': `Enlarge ${theme.name} preview`,
    });
    const image = append(coverLink, 'img', '', {
      alt: `${theme.name} on Gnarlyr`, width: 480, height: 222, loading: 'lazy', decoding: 'async',
    });
    image.addEventListener('error', () => {
      coverLink.remove();
      open.textContent = theme.name;
    }, { once: true });
    image.src = theme.previewUrl;
  }
  const colors = Array.isArray(theme.swatches)
    ? theme.swatches.filter((color) => typeof color === 'string' && /^#[\da-f]{6}$/iu.test(color)).slice(0, 5)
    : [];
  if (colors.length) {
    const row = append(card, 'div', '', { class: 'theme-swatch-row', role: 'img', 'aria-label': `Palette colors ${colors.join(', ')}` });
    for (const color of colors) {
      append(row, 'span', '', { class: 'theme-swatch-chip', title: color }).style.backgroundColor = color;
    }
  }

  const info = append(card, 'div', '', { class: 'theme-card-info' });
  const details = listingDetails(theme.id);
  append(info, 'h3', theme.name);
  const credit = append(info, 'p', '');
  if (creator) append(credit, 'a', '@' + theme.creator, {
    href: '#creator-' + theme.creator, 'data-theme-action': 'creator',
  });
  else credit.append('@' + theme.creator);
  credit.append(' · ' + [theme.licence, typeof theme.version === 'string' && 'v' + theme.version].filter(Boolean).join(' · '));
  if (typeof theme.tagline === 'string') append(info, 'p', theme.tagline);
  if (details.tags.length) renderTags(append(info, 'ul', '', { class: 'theme-tags', 'aria-label': 'Tags' }), details.tags);

  const parent = themes.get(theme.remixedFrom);
  if (parent) {
    const remix = append(append(info, 'p', ''), 'a', `Remix of ${parent.name}`, {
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
  if (counts.length) append(info, 'p', counts.join(' · '));

  const example = document.getElementById(theme.id)?.querySelector('.theme-showcase-head > div');
  if (theme.downloadUrl || theme.manifestUrl || example) {
    const actions = append(info, 'div', '', { class: 'download-actions' });
    if (theme.downloadUrl) appendDownload(actions, theme);
    if (theme.manifestUrl || theme.downloadUrl) {
      const preview = append(actions, 'button', 'View details', {
        type: 'button', class: 'button language-secondary', 'aria-haspopup': 'dialog',
        'data-theme-action': 'preview',
        'aria-label': `View ${theme.name} details`,
      });
      preview.addEventListener('click', () => openPreview(theme));
    }
    if (theme.manifestUrl) appendRemix(actions, theme);
    if (example) append(actions, 'a', 'Screenshots ↓', {
      class: 'text-link', href: '#' + theme.id, 'aria-label': `See more ${theme.name} screenshots`,
      'data-theme-action': 'screenshots',
    });
  }
  let source;
  function loadManifest() {
    return source ??= (theme.manifestUrl ? fetchManifest(theme).catch(() => undefined) : Promise.resolve());
  }
  if (example && theme.manifestUrl) {
    loadManifest().then((entry) => {
      if (!entry) return;
      const palette = append(append(example, 'div', '', { class: 'download-actions' }), 'a', 'Open palette in Companion', {
        class: 'text-link', href: themeDeepLink(entry.manifest), 'data-theme-action': 'companion',
      });
      Object.assign(palette.dataset, themeDataset(theme));
    }).catch(() => { /* The example remains usable without the palette. */ });
  }
  const keywords = [theme.name, theme.id, theme.creator, creator?.name, theme.tagline, theme.licence,
    ...details.categoryIds.map((id) => categories[id]), ...details.tags]
    .filter((value) => typeof value === 'string').join(' ').toLocaleLowerCase();
  const loadColors = async () => paletteColors((await loadManifest())?.manifest.palette, theme.swatches);
  return { ...details, card, coverLink, keywords, loadColors, colors: new Set(), id: theme.id,
    name: theme.name, creator: creator?.name ?? theme.creator };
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
  setView(results.dataset.view);
  const categoryIds = new Set(cards.flatMap((entry) => entry.categoryIds));
  fillOptions(category, Object.entries(categories).filter(([id]) => categoryIds.has(id)));
  const tags = [...new Set(cards.flatMap((entry) => entry.tags))].sort((a, b) => a.localeCompare(b));
  fillOptions(tag, tags.map((tag) => [tag, tag]));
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
  void applySort();
  updateResults();
  if (restoreFocus && cards.length) search.focus();
  if (/^#(?:gallery-theme|creator)-/u.test(location.hash)) {
    document.getElementById(location.hash.slice(1))?.scrollIntoView();
  }
  if (colorFilter.open) void loadPalettes();
}

function revealLinkedTheme(event) {
  const link = event.target.closest('a[href^="#gallery-theme-"]');
  if (link && document.getElementById(link.hash.slice(1))?.hidden) {
    resetFilters();
  }
}

results.addEventListener('click', revealLinkedTheme);
profiles.addEventListener('click', revealLinkedTheme);
search.addEventListener('input', updateResults);
category.addEventListener('change', updateResults);
tag.addEventListener('change', updateResults);
sort.addEventListener('change', applySort);
colorFilter.addEventListener('toggle', () => { if (colorFilter.open) void loadPalettes(); });
clearFilters.addEventListener('click', () => {
  resetFilters();
  search.focus();
});
for (const button of viewButtons) button.addEventListener('click', () => setView(button.dataset.themeView));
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
