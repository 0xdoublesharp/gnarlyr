import { fetchCatalog, fetchManifest, fetchThemeSource } from './catalog.js';
import { categories, colorRegions, galleryResults, listingDetails, paletteColors, paletteRegions,
  players, playerSupport, sortThemes, trackEditions } from './gallery-filters.js';
import { decodeTheme, encodeTheme } from './gtheme-codec.js';
import { themeDeepLink } from './theme-link.js';

const results = document.getElementById('catalog-themes');
const profiles = document.getElementById('creator-profiles');
const search = document.getElementById('theme-search');
const player = document.getElementById('theme-player');
const artwork = document.getElementById('theme-full-artwork');
const artworkField = document.getElementById('theme-artwork-field');
const category = document.getElementById('theme-category');
const tag = document.getElementById('theme-tag');
const sort = document.getElementById('theme-sort');
const clearFilters = document.getElementById('theme-clear-filters');
const colorGrid = document.getElementById('theme-colors');
const colorSelection = document.getElementById('theme-color-selection');
const matchAll = document.getElementById('theme-color-all');
const clearColors = document.getElementById('theme-color-clear');
const status = document.getElementById('theme-gallery-status');
const retry = document.getElementById('theme-gallery-retry');
const previewDialog = document.getElementById('theme-preview');
const previewTitle = document.getElementById('theme-preview-title');
const previewMeta = document.getElementById('theme-preview-meta');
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
const previewMotion = append(previewStage.querySelector('figcaption'), 'button', 'Play startup & shutdown',
  { type: 'button', class: 'text-link', hidden: '' });
let motionTimer;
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
  const filtered = Boolean(player.value || category.value || tag.value || selectedColors.size);
  results.dataset.mode = terms.length ? 'search' : filtered ? 'filter' : 'browse';
  clearFilters.hidden = !filtered && !terms.length;
  artworkField.hidden = !player.value;
  clearColors.hidden = !selectedColors.size;
  const selection = [...selectedColors];
  colorSelection.textContent = selection.length > 2 ? ` · ${selection.length} selected`
    : selection.length ? ' · ' + selection.join(', ') : '';
  const filters = { terms, category: category.value, tag: tag.value, selectedColors: selection,
    matchAll: matchAll.checked, player: player.value, fullArtwork: artwork.checked };
  const { visible, counts } = galleryResults(cards, filters);
  for (const entry of cards) {
    const hidden = !visible.has(entry);
    if (entry.card.hidden !== hidden) entry.card.hidden = hidden;
  }
  for (const button of colorGrid.children) {
    const count = counts.get(button.value) ?? 0;
    button.setAttribute('aria-pressed', String(selectedColors.has(button.value)));
    button.setAttribute('aria-label', `${button.value}, ${count} ${count === 1 ? 'theme' : 'themes'}`);
    button.querySelector('span').textContent = count;
  }
  const summary = visible.size ? `${visible.size} ${visible.size === 1 ? 'theme' : 'themes'}`
    : cards.length ? 'No themes match these filters.' : 'No themes are available.';
  status.textContent = fromRepository ? summary : `Showing the published catalog. ${summary}`;
}

function resetFilters() {
  search.value = category.value = tag.value = player.value = '';
  artwork.checked = matchAll.checked = false;
  selectedColors.clear();
  selectPlayer();
}

function fillOptions(select, items) {
  for (const [value, label] of items) append(select, 'option', label, { value });
  select.parentElement.hidden = !items.length;
}

function renderColorFilters() {
  for (const { name, from, to } of colorRegions) {
    const button = append(colorGrid, 'button', name, {
      type: 'button', class: 'theme-color-swatch', value: name, 'aria-controls': 'catalog-themes',
    });
    button.style.setProperty('--swatch', `linear-gradient(to right, ${from}, ${to})`);
    append(button, 'span', '0');
  }

  const buttons = [...colorGrid.children];
  let drag;
  let dragged = false;
  colorGrid.addEventListener('pointerdown', (event) => {
    const button = event.target.closest('button');
    if (!button || !event.isPrimary || event.button !== 0) return;
    button.setPointerCapture(event.pointerId);
    const start = buttons.indexOf(button);
    drag = { id: event.pointerId, start, end: start, add: !selectedColors.has(button.value) };
    dragged = false;
  });
  colorGrid.addEventListener('pointermove', (event) => {
    if (drag?.id !== event.pointerId) return;
    const hit = document.elementFromPoint(event.clientX, event.clientY);
    const end = buttons.indexOf(hit?.closest('.theme-color-swatch'));
    if (end < 0 || end === drag.end) return;
    dragged = true;
    drag.end = end;
    const low = Math.min(drag.start, end);
    const high = Math.max(drag.start, end);
    buttons.forEach((button, index) => {
      const pressed = index >= low && index <= high ? drag.add : selectedColors.has(button.value);
      button.setAttribute('aria-pressed', String(pressed));
    });
  });
  colorGrid.addEventListener('pointerup', (event) => {
    if (drag?.id !== event.pointerId || !dragged) return;
    selectedColors.clear();
    for (const button of buttons) {
      if (button.getAttribute('aria-pressed') === 'true') selectedColors.add(button.value);
    }
  });
  colorGrid.addEventListener('lostpointercapture', (event) => {
    if (drag?.id !== event.pointerId) return;
    drag = undefined;
    if (dragged) updateResults();
  });
  colorGrid.addEventListener('click', (event) => {
    const button = event.target.closest('button');
    if (!button || (event.detail && dragged)) return;
    if (!selectedColors.delete(button.value)) selectedColors.add(button.value);
    updateResults();
  });
}

function loadPalettes() {
  palettes ??= Promise.all(cards.map(async (entry) => { entry.colors = await entry.loadColors(); }));
  return palettes;
}

async function applySort() {
  if (sort.value.startsWith('colors-')) await loadPalettes();
  results.append(...sortThemes(cards, sort.value).map(({ card }) => card));
}

function renderTags(list, tags) {
  list.replaceChildren();
  list.hidden = !tags.length;
  for (const tag of tags) append(list, 'li', tag);
}

function appendDownload(parent, theme, label, style, href = theme.downloadUrl) {
  const edition = theme.motionUrl ? label.replace(' ↓', '') : '(.gtheme)';
  append(parent, 'a', label, {
    class: style, href, download: '', 'aria-label': `Download ${theme.name} ${edition}`,
  });
}

function editionLabel(track, edition, detail) {
  return [track, detail && edition].filter(Boolean).join(' · ') + ' ↓';
}

// The track the shown editions are for: the gallery player's active track, or none for All players.
function editionTrack() {
  const api = window.gnarlyrPlayer;
  if (!player.value || !api) return '';
  return api.get?.() === player.value ? api.getTrack?.() ?? ''
    : api.getProfile?.(player.value)?.defaultTrack ?? '';
}

// theme-compatibility.json lists each pack's editions by track. Downloads keep the catalog's checked
// URL for the classic pack and the published animated pack's URL.
function packEditions(theme) {
  const track = editionTrack();
  let shown = trackEditions(theme.editions, track);
  // A pack that skips this track still offers its editions, each with its track.
  if (track && !shown.length) shown = trackEditions(theme.editions);
  return shown.map((edition) => ({ ...edition,
    href: edition.sha256 === theme.sha256 ? theme.downloadUrl : theme.motionUrl }))
    .filter(({ href }) => href);
}

function appendPackActions(parent, theme, detail = false) {
  const editions = packEditions(theme);
  if (theme.motionUrl || editions.some(({ track }) => editionTrack() && track !== editionTrack())) {
    editions.forEach(({ track, label, href }, index) => appendDownload(parent, theme, editionLabel(track, label, detail),
      index ? 'button language-secondary' : 'button', href));
    return;
  }
  append(parent, 'a', detail ? 'Install in Companion' : 'Install', {
    class: 'button', href: 'gnarlyr://theme?' + new URLSearchParams({ id: theme.id }),
    'aria-label': `Install ${theme.name} in Companion`, 'data-theme-action': 'companion',
  });
  appendDownload(parent, theme, detail ? 'Download .gtheme ↓' : 'Download', 'button language-secondary');
}

function appendRemix(parent, theme) {
  // Absolute, so the link works from /{player}/themes.html.
  append(parent, 'a', 'Remix in Studio →', {
    class: 'text-link', href: new URL('../studio.html?' + new URLSearchParams({ theme: theme.id, ref: theme.creator }), import.meta.url).href,
    'aria-label': `Remix ${theme.name} in Theme Studio`,
  });
}

function previewDisplay() {
  const activeId = player.value || window.gnarlyrPlayer?.get?.() || 'echo';
  const profileScreen = window.gnarlyrPlayer?.getProfile?.(activeId)?.screen;
  if (profileScreen?.width && profileScreen?.height) return profileScreen;
  const screenText = players[activeId]?.screen;
  const match = typeof screenText === 'string' && screenText.match(/^(\d+)x(\d+)$/);
  return match ? { width: Number(match[1]), height: Number(match[2]) } : undefined;
}

function stopMotion() {
  clearTimeout(motionTimer);
  previewMotion.disabled = false;
}

function playMotion() {
  const { model, renderer } = currentPreview;
  previewMotion.disabled = true;
  const orientation = previewOrientation.value;
  const display = previewDisplay();
  let step = 0;
  function draw() {
    if (step === 16) return paintPreview();
    const closing = step >= 8;
    const power = `power_${closing ? 'off' : 'on'}_0${step % 8}`;
    renderer.paintPlayer(previewCanvas, renderer.renderPlayer(model, { orientation, display, power }));
    step++;
    motionTimer = setTimeout(draw, step === 8 ? 550 : closing ? 500 / 8 : 800 / 8);
  }
  draw();
}

function paintPreview() {
  stopMotion();
  const screen = previewScreen.value;
  const orientation = previewOrientation.value;
  const mode = previewMode.value;
  previewPlayback.hidden = screen !== 'now_playing';
  if (!currentPreview?.model) return;
  const { theme, model, renderer, albumArt } = currentPreview;
  previewMotion.hidden = !theme.motionUrl;
  const label = previewScreen.selectedOptions[0].textContent;
  const playback = previewPlayback.hidden ? '' : `, ${previewMode.selectedOptions[0].textContent}`;
  previewCanvas.setAttribute('aria-label', `${theme.name}, ${label}${playback}, ${orientation} orientation`);
  previewStage.dataset.orientation = orientation;
  renderer.paintPlayer(previewCanvas, renderer.renderPlayer(model, {
    screen, orientation, mode, albumArt, display: previewDisplay(), contrast: false,
  }));
  previewStage.hidden = false;
  previewCover.hidden = true;
}

async function previewModel(theme) {
  if (theme.motionUrl) {
    const response = await fetch(theme.motionUrl, { credentials: 'omit', signal: AbortSignal.timeout?.(8000) });
    if (!response.ok) throw new Error('Could not load animated theme.');
    const model = decodeTheme(await response.arrayBuffer());
    if (model.id !== theme.uuid) throw new Error('The theme ID does not match.');
    return model;
  }
  const source = await fetchThemeSource(theme);
  const { reports } = encodeTheme(source);
  const assets = source.assets.map((asset, index) => ({ ...asset, ...reports[index].image }));
  return { ...source, assets };
}

async function loadPreview() {
  const request = currentPreview;
  if (!request.model) {
    previewStatus.textContent = 'Loading preview…';
    previewRetry.hidden = true;
    request.pending ??= Promise.all([
      previewModel(request.theme), import('./player-renderer.js'),
      import('./player-font.js').then(({ loadTextSize }) => loadTextSize(22)),
    ]).then(([model, renderer]) => {
      request.model = model;
      request.renderer = renderer;
      // These two startup images are empty interface backdrops. Use the demo cover there.
      if (!['desktop-98', 'pocket-scope'].includes(request.theme.id)) {
        request.albumArt = renderer.selectAsset(model.assets, 'splash', 'landscape', 'medium');
      }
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

function showPlayerSupport(parent, screens, listed) {
  const { full, shared } = playerSupport(screens, listed);
  if (!full.length && !shared.length) {
    append(parent, 'p', 'Player compatibility is unspecified.');
    return;
  }
  const list = append(parent, 'dl', '', { class: 'theme-player-support', 'aria-label': 'Player compatibility' });
  for (const [label, names] of [['Full theme', full], ['Colors and shared art', shared]]) {
    if (!names.length) continue;
    append(list, 'dt', label);
    append(list, 'dd', names.join(', '));
  }
}

function openPreview(theme, creator, parent, example, screens, listed) {
  if (currentPreview?.theme !== theme) currentPreview = { theme };
  Object.assign(previewDialog.dataset, themeDataset(theme), { mode: results.dataset.mode });
  previewTitle.textContent = theme.name;
  previewMeta.replaceChildren();
  if (creator) appendPreviewLink(previewMeta, '@' + theme.creator, '#creator-' + theme.creator, 'creator');
  else previewMeta.append('@' + theme.creator);
  previewMeta.append(' · ' + [theme.licence, !theme.motionUrl && typeof theme.version === 'string' && 'v' + theme.version].filter(Boolean).join(' · '));
  const counts = [['download', 'downloads'], ['remix', 'remixes']].flatMap(([singular, plural]) => {
    const count = theme.counts?.[plural];
    return Number.isSafeInteger(count) && count >= 0
      ? [`${count.toLocaleString()} ${count === 1 ? singular : plural}`] : [];
  });
  if (counts.length) previewMeta.append(' · ' + counts.join(' · '));
  previewDescription.textContent = typeof theme.tagline === 'string' ? theme.tagline : '';
  previewDescription.hidden = !previewDescription.textContent;
  const compatibility = document.getElementById('theme-preview-compatibility');
  compatibility.replaceChildren();
  showPlayerSupport(compatibility, screens, listed);
  renderTags(previewTags, listingDetails(theme.id).tags);
  previewActions.replaceChildren();
  if (theme.downloadUrl) {
    appendPackActions(previewActions, theme, true);
    appendPreviewLink(previewActions, 'USB install steps', '#install-theme');
  }
  if (theme.manifestUrl) appendRemix(previewActions, theme);
  if (parent) {
    const remix = appendPreviewLink(previewActions, `Remix of ${parent.name}`, '#' + cardId(parent.id), 'remix-parent');
    Object.assign(remix.dataset, themeDataset(parent));
  }
  if (example) appendPreviewLink(previewActions, 'Screenshots', '#' + theme.id, 'screenshots');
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

function appendPreviewLink(container, label, href, action) {
  const link = append(container, 'a', label, { href, ...(container === previewActions && { class: 'text-link' }) });
  if (action) link.dataset.themeAction = action;
  link.addEventListener('click', () => previewDialog.close());
  return link;
}

function renderCard(theme, themes, creator, screens, listed) {
  const card = append(results, 'article', '', { id: cardId(theme.id), class: 'download-card theme-gallery-card' });
  Object.assign(card.dataset, themeDataset(theme));
  const example = document.getElementById(theme.id)?.querySelector('.theme-showcase-head > div');
  const body = append(card, 'div', '', { class: 'theme-card-body' });
  if (theme.previewUrl) {
    const image = append(body, 'img', '', {
      alt: '', width: 480, height: 222, loading: 'lazy', decoding: 'async',
    });
    image.addEventListener('error', () => image.remove(), { once: true });
    image.src = theme.previewUrl;
  }
  const colors = Array.isArray(theme.swatches)
    ? theme.swatches.filter((color) => typeof color === 'string' && /^#[\da-f]{6}$/iu.test(color)).slice(0, 5)
    : [];
  if (colors.length) {
    const row = append(body, 'span', '', { class: 'theme-swatch-row', role: 'img', 'aria-label': `Palette colors ${colors.join(', ')}` });
    for (const color of colors) {
      append(row, 'span', '', { class: 'theme-swatch-chip', title: color }).style.backgroundColor = color;
    }
  }

  const details = listingDetails(theme.id);
  const tagline = typeof theme.tagline === 'string' ? theme.tagline.trim() : '';
  append(body, 'h3', theme.name);
  append(body, 'p', tagline || details.tags.join(' · ') || `By @${theme.creator}`);
  const open = append(body, 'button', 'Preview & details', {
    type: 'button', class: 'theme-cover-open', 'aria-haspopup': 'dialog',
    'aria-label': `Preview & details for ${theme.name}`, 'data-theme-action': 'details',
  });
  open.addEventListener('click', () => openPreview(theme, creator, themes.get(theme.remixedFrom), example, screens, listed));
  let actions;
  if (theme.downloadUrl) {
    actions = append(card, 'div', '', { class: 'theme-card-actions' });
    appendPackActions(actions, theme);
  } else if (theme.manifestUrl) appendRemix(card, theme);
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
  return { ...details, card, keywords, loadColors, screens, players: listed, regions: paletteRegions(colors),
    colors: new Set(), id: theme.id, name: theme.name, creator: creator?.name ?? theme.creator, theme, actions };
}

async function load() {
  const restoreFocus = document.activeElement === retry;
  retry.hidden = true;
  status.textContent = 'Loading themes…';
  let catalog;
  let compatibility;
  try {
    [catalog, compatibility] = await Promise.all([
      fetchCatalog(),
      fetch(new URL('theme-compatibility.json', import.meta.url), { cache: 'no-cache' })
        .then((response) => response.ok ? response.json() : {})
        .catch(() => ({})),
    ]);
  } catch {
    status.textContent = 'The theme gallery is unavailable. You can still browse the examples below.';
    retry.hidden = false;
    if (restoreFocus) retry.focus();
    return;
  }

  const themes = new Map(catalog.themes.map((theme) => [theme.id, theme]));
  const creators = new Map(catalog.creators.map((creator) => [creator.handle, creator]));
  fromRepository = catalog.fromRepository;
  cards = catalog.themes.map((theme) => {
    const support = compatibility?.[theme.sha256];
    if (theme.downloadUrl && /^[a-z0-9-]+-\d+\.\d+\.\d+\.gtheme$/u.test(support?.motion)) {
      theme.motionUrl = new URL('packs/' + support.motion, import.meta.url).href;
    }
    theme.editions = support?.editions;
    return renderCard(theme, themes, creators.get(theme.creator), support?.screens ?? support, support?.players);
  });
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
}

function revealLinkedTheme(event) {
  const link = event.target.closest('a[href^="#gallery-theme-"]');
  if (link && document.getElementById(link.hash.slice(1))?.hidden) {
    resetFilters();
  }
}

function renderEditions() {
  for (const { theme, actions } of cards) {
    if (!actions) continue;
    actions.replaceChildren();
    appendPackActions(actions, theme);
  }
}

function selectPlayer() {
  const url = new URL(location.href);
  // ?player=all keeps All players when the visitor's own player would otherwise apply.
  url.searchParams.set('player', player.value || 'all');
  if (player.value) window.gnarlyrPlayer?.set(player.value, { persist: true, updateUrl: false });
  try {
    history.replaceState(history.state, '', url);
  } catch { /* Non-HTTP preview URLs keep working without history updates. */ }
  renderEditions();
  updateResults();
}

fillOptions(player, Object.entries(players).map(([id, { name }]) => [id, name]));
// An explicit ?player= wins, then the route's or the visitor's own player; otherwise All players.
const initialGalleryPlayer = new URLSearchParams(location.search).get('player') ?? '';
player.value = initialGalleryPlayer === 'all' ? ''
  : (initialGalleryPlayer && window.gnarlyrPlayer?.normalize(initialGalleryPlayer)) || initialGalleryPlayer
    || window.gnarlyrPlayer?.chosen?.() || '';
if (!player.value) player.selectedIndex = 0;
// The header menu changes the player or its track.
document.addEventListener('gnarlyr:player-change', ({ detail }) => {
  if (detail?.player && player.value && player.value !== detail.player
    && [...player.options].some(({ value }) => value === detail.player)) {
    player.value = detail.player;
    updateResults();
  }
  renderEditions();
});
document.addEventListener('gnarlyr:track-change', renderEditions);
previewDialog.addEventListener('click', revealLinkedTheme);
profiles.addEventListener('click', revealLinkedTheme);
search.addEventListener('input', updateResults);
category.addEventListener('change', updateResults);
tag.addEventListener('change', updateResults);
player.addEventListener('change', selectPlayer);
artwork.addEventListener('change', updateResults);
sort.addEventListener('change', applySort);
renderColorFilters();
matchAll.addEventListener('change', updateResults);
clearColors.addEventListener('click', () => {
  selectedColors.clear();
  matchAll.checked = false;
  updateResults();
  colorGrid.firstElementChild.focus();
});
clearFilters.addEventListener('click', () => {
  resetFilters();
  search.focus();
});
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
previewMotion.addEventListener('click', playMotion);
previewDialog.addEventListener('close', stopMotion);
void load();
