// The local viewer can share an origin with an earlier, live-release preview.
(() => {
  const releases = window.gnarlyrReleases;
  if (!releases) return;
  releases.refresh({ releases: [] });
  const tags = new Set(Object.values(releases.config.targets)
    .map(target => target.releases.prerelease)
    .filter(entry => entry?.previewOnly)
    .map(entry => entry.tag));
  for (const link of document.querySelectorAll('a[href]')) {
    const segments = link.getAttribute('href').split('/');
    if (!segments.some(segment => tags.has(segment))) continue;
    link.removeAttribute('href');
    link.setAttribute('aria-disabled', 'true');
    link.title = 'Local preview only. This release has not been published.';
    const card = link.closest('.download-card');
    if (card && !card.querySelector('[data-local-preview]')) {
      const notice = document.createElement('p');
      notice.setAttribute('data-local-preview', '');
      notice.textContent = 'Local preview only. Alpha downloads are disabled.';
      card.append(notice);
    }
  }
})();
