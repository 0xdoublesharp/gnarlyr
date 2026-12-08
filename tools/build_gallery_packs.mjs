import { readFile } from 'node:fs/promises';
import { readManifestAssets } from '../site/studio/asset-io.js';
import { encodeTheme } from '../site/studio/gtheme-codec.js';

const packs = {};
for (const slug of process.argv.slice(2)) {
  if (!/^[a-z0-9]+(?:-[a-z0-9]+)*$/u.test(slug)) throw new Error('Invalid gallery theme ID');
  const folder = new URL(`../examples/themes/${slug}/`, import.meta.url);
  const manifest = JSON.parse(await readFile(new URL('theme.json', folder), 'utf8'));
  if ([manifest, ...manifest.assets].some(({ dither }) => dither && dither !== 'none')) {
    throw new Error(`${slug} uses dithering that Theme Studio does not support`);
  }
  const assets = await readManifestAssets(manifest, async (file) => new Blob([await readFile(new URL(file, folder))]));
  const { bytes } = encodeTheme({ ...manifest, assets });
  packs[slug] = Buffer.from(bytes).toString('base64');
}
process.stdout.write(JSON.stringify(packs));
