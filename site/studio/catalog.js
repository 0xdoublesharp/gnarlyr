import { readPalette } from './gtheme-codec.js';

const siteRoot = new URL('../', import.meta.url);
// The same public feed used by Companion's Theme Store.
const repository = 'https://raw.githubusercontent.com/0xdoublesharp/gnarlyr/main/';
const repositoryCatalog = new URL('site/themes-catalog.json', repository);
const publishedCatalog = new URL('themes-catalog.json', siteRoot);
const localPreview = ['localhost', '127.0.0.1', '[::1]'].includes(siteRoot.hostname);
const slug = /^[a-z0-9](?:[a-z0-9-]{0,62}[a-z0-9])?$/u;
const releasePack = /^\/0xdoublesharp\/gnarlyr\/releases\/download\/[^/%]+\/[^/%]+\.gtheme$/u;
let catalog;

function parseUrl(value, base) {
  if (typeof value !== 'string' || !value.trim()) return;
  try {
    const url = new URL(/^\/(?!\/)/u.test(value) ? `.${value}` : value, base);
    if (!url.username && !url.password && !url.hash) return url;
  } catch {
    return;
  }
}

function siteAsset(url) {
  return url && (url.origin === 'https://gnarlyr.com' ||
    url.href.startsWith(siteRoot.href) ||
    (url.href.startsWith(repository) && !/%(?:2f|5c|25)/iu.test(url.pathname)));
}

async function readCatalog(url) {
  const response = await fetch(url, { credentials: 'omit', signal: AbortSignal.timeout?.(8000) });
  if (!response.ok) throw new Error('The theme gallery is unavailable.');
  const data = await response.json();
  if (data?.version !== 1 || !Array.isArray(data.themes) || !Array.isArray(data.creators)) {
    throw new Error('Unknown theme gallery format.');
  }
  const fromRepository = url === repositoryCatalog;
  const ids = new Set();
  const themes = data.themes.map((theme) => {
    if (typeof theme?.id !== 'string' || !slug.test(theme.id) || ids.has(theme.id) ||
      typeof theme.name !== 'string' || typeof theme.licence !== 'string' ||
      typeof theme.creator !== 'string' || !slug.test(theme.creator)) {
      throw new Error('Invalid theme gallery listing.');
    }
    ids.add(theme.id);
    const preview = parseUrl(theme.previewUrl, url);
    const pack = parseUrl(theme.downloadUrl, url);
    const downloadable = typeof theme.sha256 === 'string' && /^[\da-f]{64}$/u.test(theme.sha256) &&
      pack?.pathname.endsWith('.gtheme') && (siteAsset(pack) ||
        (pack.origin === 'https://github.com' && releasePack.test(pack.pathname) && !pack.search));
    const publishedSource = `studio/examples/${theme.id}/theme.json`;
    const manifestUrl = theme.source === publishedSource
      ? new URL(fromRepository ? `examples/themes/${theme.id}/theme.json` : publishedSource,
        fromRepository ? repository : siteRoot).href
      : undefined;
    const localPack = localPreview && !fromRepository && pack?.origin === 'https://gnarlyr.com' &&
      pack.pathname.startsWith('/studio/packs/');
    return { ...theme, previewUrl: siteAsset(preview) ? preview.href : undefined,
      downloadUrl: downloadable ? (localPack ? new URL(pack.pathname, siteRoot) : pack).href : undefined, manifestUrl };
  });
  const creators = data.creators.map((creator) => {
    if (typeof creator?.handle !== 'string' || !slug.test(creator.handle) || typeof creator.name !== 'string') {
      throw new Error('Invalid theme creator.');
    }
    const website = parseUrl(creator.url);
    return { ...creator, url: website?.protocol === 'https:' ? website.href : undefined };
  });
  return { ...data, themes, creators, fromRepository };
}

export function fetchCatalog() {
  catalog ??= readCatalog(localPreview ? publishedCatalog : repositoryCatalog)
    .catch(() => readCatalog(localPreview ? repositoryCatalog : publishedCatalog))
    .catch(() => {
      catalog = undefined;
      throw new Error('The theme gallery is unavailable.');
    });
  return catalog;
}

export async function fetchManifest(theme) {
  if (!theme.manifestUrl) throw new Error('Unknown gallery theme source.');
  const url = new URL(theme.manifestUrl);
  const response = await fetch(url, { credentials: 'omit', signal: AbortSignal.timeout?.(8000) });
  if (!response.ok) throw new Error(`Could not load ${theme.name}.`);
  const manifest = await response.json();
  return { manifest: { ...manifest, palette: readPalette(manifest.palette) }, url };
}

export async function fetchThemeSource(theme) {
  const [{ manifest, url }, { readManifestAssets }] = await Promise.all([
    fetchManifest(theme), import('./asset-io.js'),
  ]);
  const assets = await readManifestAssets(manifest, async (file) => {
    const response = await fetch(new URL(file, url), { credentials: 'omit', signal: AbortSignal.timeout?.(8000) });
    if (!response.ok) throw new Error('Could not load ' + file + '.');
    return response.blob();
  });
  return { ...manifest, assets };
}
