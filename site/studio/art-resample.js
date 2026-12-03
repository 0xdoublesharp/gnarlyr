function lanczos(distance) {
  if (distance === 0) return 1;
  if (distance >= 3) return 0;
  const angle = Math.PI * distance;
  return Math.sin(angle) / angle * (Math.sin(angle / 3) / (angle / 3));
}

function sampling(input, output, scale) {
  const offset = Math.max(0, (input - output * scale) / 2);
  const shrinking = scale > 1;
  const radius = shrinking ? 3 * scale : 1;
  return Array.from({ length: output }, (_, pixel) => {
    const center = offset + (pixel + 0.5) * scale - 0.5;
    const first = Math.max(0, Math.ceil(center - radius));
    const last = Math.min(input - 1, Math.floor(center + radius));
    const weights = new Float64Array(last + 1 - first);
    let total = 0;
    for (let i = 0; i < weights.length; i++) {
      const distance = Math.abs(first + i - center);
      weights[i] = shrinking ? lanczos(distance / scale) : Math.max(0, 1 - distance);
      total += weights[i];
    }
    for (let i = 0; i < weights.length; i++) weights[i] /= total;
    return { first, weights };
  });
}

function filterAndTranspose(source, width, height, channels, spans) {
  const result = new Float32Array(spans.length * height * 3);
  for (let y = 0; y < height; y++) {
    for (let x = 0; x < spans.length; x++) {
      const { first, weights } = spans[x];
      let at = (y * width + first) * channels;
      let red = 0;
      let green = 0;
      let blue = 0;
      for (const weight of weights) {
        red += weight * source[at];
        green += weight * source[at + 1];
        blue += weight * source[at + 2];
        at += channels;
      }
      const target = (x * height + y) * 3;
      result[target] = red;
      result[target + 1] = green;
      result[target + 2] = blue;
    }
  }
  return result;
}

export function fitOpaqueArtwork(image, [width, height]) {
  if (image.width === width && image.height === height) return image;
  const scale = Math.min(image.width / width, image.height / height);
  const columns = sampling(image.width, width, scale);
  const rows = sampling(image.height, height, scale);
  const horizontal = filterAndTranspose(image.rgba, image.width, image.height, 4, columns);
  const pixels = filterAndTranspose(horizontal, image.height, width, 3, rows);
  const rgba = new Uint8ClampedArray(width * height * 4);
  for (let i = 0, at = 0; i < rgba.length; i += 4, at += 3) {
    rgba[i] = pixels[at];
    rgba[i + 1] = pixels[at + 1];
    rgba[i + 2] = pixels[at + 2];
    rgba[i + 3] = 255;
  }
  return { width, height, rgba };
}
