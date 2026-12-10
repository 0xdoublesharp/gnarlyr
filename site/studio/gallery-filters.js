import { hexColor } from './art-codec.js';
import { fromHex } from './palette.js';

export const categories = {
  arcade: 'Arcade & games',
  cassette: 'Cassette & hi-fi',
  computers: 'Computers & web',
  film: 'Film & TV',
  instruments: 'Instrument panels',
  synthwave: 'Neon & synthwave',
  space: 'Space & sci-fi',
};

const defaultPlayers = {
  echo: { name: 'ECHO', screen: '480x222' },
  'echo-mini': { name: 'ECHO MINI', screen: '320x170' },
  'fosi-neo': { name: 'Fosi Audio DAP Neo', screen: '320x240' },
};

export const players = Array.isArray(globalThis.GNARLYR_PLAYERS_CONFIG?.players)
  ? Object.fromEntries(globalThis.GNARLYR_PLAYERS_CONFIG.players.map((entry) => [
    entry.id,
    {
      name: entry.galleryName || entry.shortName || entry.name,
      screen: `${entry.screen.width}x${entry.screen.height}`,
    },
  ]))
  : defaultPlayers;

export function playerFit(screens, player) {
  if (!Array.isArray(screens) || !Object.hasOwn(players, player)) return undefined;
  return screens.every((screen) => screen === players[player].screen) ? 'full' : 'shared';
}

// The website keeps browsing metadata alongside its filters. The shared v1 catalog
// is also read by released Companion builds that check for unknown fields.
const listings = {
  'pocket-scope': ['2026-11-26', ['instruments'], ['CRT', 'Dark', 'Phosphor']],
  'desktop-98': ['2026-11-26', ['computers'], ['Desktop UI', 'Light', 'Windows 98']],
  'vice-86': ['2026-11-26', ['cassette', 'synthwave'], ['Cassette', 'Sunset', 'Vaporwave']],
  'orbital-holiday': ['2026-11-28', ['space'], ['Poster art', 'Space travel', 'Warm']],
  'poly-drift': ['2026-11-28', ['arcade', 'synthwave'], ['Low-poly', 'Neon', 'Racing']],
  'dead-channel': ['2026-11-28', ['film'], ['Broadcast', 'CRT', 'Glitch']],
  'prism-drive': ['2026-11-28', ['arcade'], ['Cartridge', 'Pastel', 'Translucent']],
  'parallax-coast': ['2026-11-28', ['arcade'], ['Coast', 'Pixel art', 'Platformer']],
  bathysignal: ['2026-11-28', ['instruments'], ['Dark', 'Sonar', 'Underwater']],
  'webring-fm': ['2026-11-28', ['computers'], ['Desktop UI', 'Dial-up', 'Pixel art']],
  'ghost-cartridge': ['2026-11-28', ['arcade'], ['Handheld', 'Monochrome', 'Pixel art']],
  'rental-planet': ['2026-11-28', ['film', 'space'], ['Poster art', 'Space travel', 'VHS']],
  'owl-really': ['2026-11-28', ['computers'], ['Forums', 'Meme', 'Pixel art']],
  'rocket-relay': ['2026-11-28', ['space'], ['Comic art', 'Halftone', 'Robot']],
  'basement-copy': ['2026-11-28', ['cassette'], ['Cassette', 'Gig poster', 'Grunge']],
  'ribbon-pop': ['2026-11-28', ['cassette'], ['Cassette', 'Pastel', 'Stickers']],
  'side-a': ['2026-11-28', ['cassette'], ['Cassette', 'Metal', 'Portable stereo']],
};

export function listingDetails(id) {
  const [added, categoryIds = [], tags = []] = Object.hasOwn(listings, id) ? listings[id] : [];
  return { added, categoryIds, tags };
}

export function paletteColors(palette, swatches) {
  const values = palette ?? (Array.isArray(swatches)
    ? swatches.filter((value) => typeof value === 'string' && /^#[\da-f]{6}$/iu.test(value)).map(fromHex)
    : []);
  return new Set(Array.from(values, hexColor));
}

function colorOrder(hex) {
  const [r, g, b] = hex.slice(1).match(/../g).map((value) => parseInt(value, 16));
  const max = Math.max(r, g, b);
  const min = Math.min(r, g, b);
  const range = max - min;
  if (range <= 16) return max + min;
  const hue = max === r ? (g - b) / range : max === g ? 2 + (b - r) / range : 4 + (r - g) / range;
  const band = (Math.round(hue * 2) + 12) % 12;
  return (band + 1) * 512 + max + min;
}

export function uniqueColors(entries) {
  const colors = new Set(entries.flatMap(({ colors }) => [...colors]));
  return [...colors].map((hex) => ({ hex, order: colorOrder(hex) }))
    .sort((a, b) => a.order - b.order || a.hex.localeCompare(b.hex))
    .map(({ hex }) => hex);
}

export function matchesFilters({ keywords, categoryIds, tags, colors, screens },
  { terms, category, tag, selectedColors, player, fullArtwork }) {
  const fit = playerFit(screens, player);
  return (!player || (fit !== undefined && (!fullArtwork || fit === 'full'))) &&
    (!category || categoryIds.includes(category)) && (!tag || tags.includes(tag)) &&
    terms.every((term) => keywords.includes(term)) && selectedColors.every((color) => colors.has(color));
}

const collator = new Intl.Collator(undefined, { sensitivity: 'base', numeric: true });

export function sortThemes(entries, sort) {
  if (sort === 'catalog') return entries;
  const [field, order] = sort.split('-');
  const direction = order === 'desc' ? -1 : 1;
  return [...entries].sort((a, b) => {
    if (field === 'added' && Boolean(a.added) !== Boolean(b.added)) return a.added ? -1 : 1;
    const nameOrder = collator.compare(a.name, b.name);
    const primary = field === 'colors' ? a.colors.size - b.colors.size
      : field === 'added' ? (a.added ?? '').localeCompare(b.added ?? '')
      : field === 'creator' ? collator.compare(a.creator, b.creator) : nameOrder;
    return direction * primary || nameOrder || a.id.localeCompare(b.id);
  });
}
