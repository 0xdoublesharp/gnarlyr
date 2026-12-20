import { readFile } from 'node:fs/promises';
import { readManifestAssets } from '../site/studio/asset-io.js';
import { encodeTheme } from '../site/studio/gtheme-codec.js';

const screenSlots = new Set(['home', 'now_playing', 'list', 'splash']);

async function buildPack(slug, folder, manifest) {
  if ([manifest, ...manifest.assets].some(({ dither }) => dither && dither !== 'none')) {
    throw new Error(`${slug} uses dithering that Theme Studio does not support`);
  }
  const assets = await readManifestAssets(manifest, async (file) => new Blob([await readFile(new URL(file, folder))]));
  const { bytes } = encodeTheme({ ...manifest, assets });
  const full = assets.filter(({ slot, tile }) => screenSlots.has(slot) && !tile);
  const screens = new Set(full.map(({ width, height }) => `${Math.max(width, height)}x${Math.min(width, height)}`));
  // docs/theme-format.md: 1.0 takes one panel per (slot, orientation, text size) and no power frames.
  const tuples = new Map();
  for (const { slot, orientation, text_size } of full) {
    const tuple = [slot, orientation, text_size].join(' ');
    tuples.set(tuple, (tuples.get(tuple) ?? 0) + 1);
  }
  const frames = assets.filter(({ slot }) => /^power_(?:on|off)_\d\d$/u.test(slot)).length;
  return { data: Buffer.from(bytes).toString('base64'), screens: [...screens].sort(), frames,
    panels: Math.max(0, ...tuples.values()) };
}

async function editions(slug, motion) {
  if (!/^[a-z0-9]+(?:-[a-z0-9]+)*$/u.test(slug)) throw new Error('Invalid gallery theme ID');
  const folder = new URL(`../examples/themes/${slug}/`, import.meta.url);
  const manifest = JSON.parse(await readFile(new URL('theme.json', folder), 'utf8'));
  const pack = await buildPack(slug, folder, manifest);
  if (motion) {
    const extra = JSON.parse(await readFile(new URL('motion.json', folder), 'utf8'));
    pack.motion = await buildPack(slug, folder, {
      ...manifest, version: extra.version, assets: [...manifest.assets, ...extra.assets],
    });
  }
  return pack;
}

const packs = {};
for (const entry of process.argv.slice(2)) {
  const optional = entry.startsWith('--optional=');
  const motion = entry.startsWith('--motion=');
  const slug = optional || motion ? entry.split('=')[1] : entry;
  try {
    packs[slug] = await editions(slug, motion);
  } catch (error) {
    if (!optional) throw error;
  }
}
process.stdout.write(JSON.stringify(packs));
