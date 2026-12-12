// The local viewer can share an origin with an earlier, live-release preview.
(() => {
  const brand = PLAYERS_CONFIG.repository.split('/').pop();
  const releases = window[brand + 'Releases'];
  if (!releases) return;
  const targets = releases.config.targets;
  const tags = new Set(Object.values(targets)
    .flatMap(target => Object.values(target.releases))
    .filter(entry => entry?.previewOnly)
    .map(entry => entry.tag));
  const stable = targets.echo?.releases.stable;
  function disablePreviewLinks() {
    for (const link of document.querySelectorAll('a[href]')) {
      const segments = link.getAttribute('href').split('/');
      const tag = segments.find(segment => tags.has(segment));
      if (!tag) continue;
      link.removeAttribute('href');
      link.setAttribute('aria-disabled', 'true');
      link.title = 'Local preview only. This release has not been published.';
      const card = link.closest('.download-card');
      if (card && !card.querySelector('[data-local-preview]')) {
        const notice = document.createElement('p');
        notice.setAttribute('data-local-preview', '');
        notice.textContent = tag === stable?.tag
          ? 'Local preview only. Stable downloads are disabled.'
          : 'Local preview only. Alpha downloads are disabled.';
        card.append(notice);
      }
    }
  }
  document.addEventListener(brand + ':releases-updated', disablePreviewLinks);
  releases.refresh({ releases: [] });

  // comparison.js redraws both column headers when the visitor changes player.
  if (stable?.previewOnly) {
    for (const heading of document.querySelectorAll(`thead [data-player="${brand}"] small`)) {
      const update = () => {
        if (heading.textContent === 'ECHO') heading.textContent = 'ECHO · ' + stable.tag;
      };
      new MutationObserver(update).observe(heading, { childList: true });
      update();
    }
  }
})();
