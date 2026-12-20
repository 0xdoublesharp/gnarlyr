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

// The build's theme-compatibility.json lists the players with full artwork in a pack. Without that
// list, the pack's full-screen artwork sizes decide.
export function playerFit(screens, player, listed) {
  if (!Array.isArray(screens) || !Object.hasOwn(players, player)) return undefined;
  if (Array.isArray(listed)) return listed.includes(player) ? 'full' : 'shared';
  return !screens.length || screens.includes(players[player].screen) ? 'full' : 'shared';
}

export function playerSupport(screens, listed) {
  const groups = { full: [], shared: [] };
  for (const [id, { name }] of Object.entries(players)) {
    const fit = playerFit(screens, id, listed);
    if (fit) groups[fit].push(name);
  }
  return groups;
}

// A pack lists one edition per track it loads on (docs/theme-format.md). With a track, show that
// track's edition; without one, each distinct edition once, newest track first.
export function trackEditions(editions, track) {
  const valid = Array.isArray(editions) ? editions.filter((edition) => typeof edition?.track === 'string'
    && typeof edition.label === 'string' && /^[\da-f]{64}$/u.test(edition.sha256 ?? '')) : [];
  if (track) return valid.filter((edition) => edition.track === track);
  const seen = new Set();
  return valid.toReversed().filter(({ sha256 }) => !seen.has(sha256) && seen.add(sha256));
}

// The website keeps browsing metadata alongside its filters. The shared v1 catalog
// is also read by released Companion builds that check for unknown fields.
const listings = {
  'gnaramp': ['2026-12-16', ['computers', 'instruments'], ['Winamp', 'Pixel art', 'Spectrum', 'Dark']],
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
  dcc: ['2026-12-20', ['synthwave'], ['Amber', 'Dark', 'Neon']],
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

const hueBands = [
  ['Red', -15, 12], ['Orange', 12, 38], ['Yellow', 38, 72], ['Green', 72, 158],
  ['Teal', 158, 192], ['Blue', 192, 250], ['Purple', 250, 304], ['Pink', 304, 345],
];

export const colorRegions = [
  ...hueBands.map(([name, start, end]) => ({ name, from: `hsl(${start} 82% 65%)`, to: `hsl(${end} 82% 65%)` })),
  { name: 'Brown', from: '#75442c', to: '#c18a5b' },
  { name: 'Black', from: '#090a10', to: '#292934' },
  { name: 'Gray', from: '#565561', to: '#c1c1cc' },
  { name: 'White', from: '#e6e5ef', to: '#ffffff' },
];

function swatchRegions(hex) {
  const [r, g, b] = hex.slice(1).match(/../g).map((value) => parseInt(value, 16));
  const max = Math.max(r, g, b);
  const min = Math.min(r, g, b);
  const range = max - min;
  // Slight tints in whites, blacks and grays should not match saturated hues.
  if (min >= 210 && max >= 232) return ['White'];
  if (max <= 36) return ['Black'];
  if (range <= 16 || range < max * 0.14) return ['Gray'];
  const sector = max === r ? (g - b) / range : max === g ? 2 + (b - r) / range : 4 + (r - g) / range;
  const hue = (sector * 60 + 360) % 360;
  if (hue >= 9 && hue < 50 && max < 160) return ['Brown'];

  // Overlap neighboring regions, including red across the 360° boundary.
  const overlap = 4;
  return hueBands.filter(([, start, end]) =>
    (hue - start + overlap + 360) % 360 <= end - start + 2 * overlap).map(([name]) => name);
}

export function paletteRegions(swatches) {
  return new Set(swatches.flatMap(swatchRegions));
}

export function matchesFilters({ keywords, categoryIds, tags, screens, players: listed },
  { terms, category, tag, player, fullArtwork }) {
  const fit = playerFit(screens, player, listed);
  return (!player || (fit !== undefined && (!fullArtwork || fit === 'full'))) &&
    (!category || categoryIds.includes(category)) && (!tag || tags.includes(tag)) &&
    terms.every((term) => keywords.includes(term));
}

export function galleryResults(entries, filters) {
  const { selectedColors, matchAll } = filters;
  const visible = new Set();
  const counts = new Map();
  for (const entry of entries) {
    if (!matchesFilters(entry, filters)) continue;
    const hasColor = (name) => entry.regions.has(name);
    const matches = !selectedColors.length ||
      (matchAll ? selectedColors.every(hasColor) : selectedColors.some(hasColor));
    if (matches) visible.add(entry);
    if (!matchAll || matches) {
      for (const name of entry.regions) counts.set(name, (counts.get(name) ?? 0) + 1);
    }
  }
  return { visible, counts };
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
