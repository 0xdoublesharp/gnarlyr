// Production-only Umami pageviews and interactions.
(() => {
  const config = document.currentScript?.dataset;
  if (!config || window.name === 'umami.disabled' || location.protocol !== 'https:' || location.hostname !== config.domain) return;
  const analyticsOrigin = 'https://umami.apps.doublesharp.com';
  const allowedPaths = config.paths?.split(',') || [];
  if (!allowedPaths.includes(location.pathname)) return;

  let referrer = '';
  try {
    const source = new URL(document.referrer);
    if (source.protocol === 'https:' || source.protocol === 'http:') referrer = source.origin + '/';
  } catch { /* Direct navigation. */ }

  const page = {
    website: config.websiteId,
    hostname: location.hostname,
    url: location.pathname,
    title: document.title,
    language: navigator.language,
    referrer,
  };
  const routePath = page.url.replace(/^\/(?:echo|echo-mini|fosi-dap-neo)(?=\/)/, '');

  function trackingEnabled() {
    return navigator.doNotTrack !== '1' && navigator.doNotTrack !== 'yes' &&
      !navigator.globalPrivacyControl && !localStorage.getItem('umami.disabled');
  }

  const referralKey = 'gnarlyr.theme-referral';
  const validHandle = (handle) => typeof handle === 'string' &&
    handle.length >= 2 && handle.length <= 32 && !/[^a-z0-9_-]/i.test(handle);
  const attributed = new Set(['download', 'studio_export', 'theme_share']);
  let referral;
  try {
    if (trackingEnabled()) {
      const current = new URL(location.href);
      const query = current.searchParams.get('ref');
      const hash = page.url === '/studio.html' ? new URLSearchParams(current.hash.slice(1)).get('ref') : null;
      referral = [query, hash].find(validHandle)?.toLowerCase();
      const stored = sessionStorage.getItem(referralKey);
      if (validHandle(stored)) referral = stored.toLowerCase();
      else if (referral) sessionStorage.setItem(referralKey, referral);
    }
  } catch { /* Storage restrictions leave the page usable. */ }

  function send(name, data) {
    try {
      if (!trackingEnabled()) return;
      if (referral && attributed.has(name)) data = { ...data, ref: referral };

      const payload = name ? { ...page, name, data } : page;
      return fetch(analyticsOrigin + '/api/send', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        credentials: 'omit',
        referrerPolicy: 'no-referrer',
        keepalive: true,
        signal: AbortSignal.timeout(1500),
        body: JSON.stringify({ type: 'event', payload }),
      }).catch(() => {});
    } catch { /* Analytics must not interrupt the site. */ }
  }

  const localeCodes = ['en', 'es', 'de', 'ja', 'fr', 'pt', 'zh'];
  const siteActions = new Set(['install', 'manual', 'shop', 'explore', 'choose', 'compare', 'themes']);
  const deckNames = ['now-playing', 'themes', 'hardware', 'companion'];
  const controlValues = {
    players: ['all', 'firmware', 'echo', 'mini', 'neo', 'rknano', 'y1', 'rockbox', 'hardware'],
    priority: ['even', 'library', 'session', 'audio', 'connection'],
  };
  // Match published offers by site and path, then send only these reporting labels.
  const retailerOffers = new Map([
    ['amazon/dp/b0gk61y1fd', ['amazon', 'echo', 'amazon-echo']],
    ['amazon/dp/b0fcrml8l5', ['amazon', 'echo-mini', 'amazon-echo-mini']],
    ['amazon/dp/b0dktbw4nq', ['amazon', 'hiby-r1', 'amazon-hiby-r1']],
    ['amazon/dp/b0h2p1mff5', ['amazon', 'echo-nano', 'amazon-echo-nano']],
    ['amazon/dp/b0h6p5hwqc', ['amazon', 'hidizs-ap30', 'amazon-hidizs-ap30']],
    ['amazon/dp/b0hcc3hngx', ['amazon', 'shanling-q2', 'amazon-shanling-q2']],
    ['amazon/dp/b0hhd6nkcf', ['amazon', 'fosi-dap-neo', 'amazon-fosi-dap-neo']],
    ['amazon/dp/b0ghntdbr9', ['amazon', 'snowsky-disc', 'amazon-snowsky-disc']],
    ['amazon/dp/b0gx9h3cpj', ['amazon', 'innioasis-y1', 'amazon-innioasis-y1']],
    ['amazon/dp/b07vwk4fp3', ['amazon', 'surfans-f20', 'amazon-surfans-f20']],
    ['amazon/dp/b0gysdp7kt', ['amazon', 'shanling-m0-pura', 'amazon-shanling-m0-pura']],
    ['aliexpress/e/_c3rytqbh', ['aliexpress', 'echo', 'pandag-store']],
    ['aliexpress/e/_c3l6aw9p', ['aliexpress', 'echo', 'stone-digital-store']],
    ['aliexpress/e/_c3vny3ex', ['aliexpress', 'echo', 'stars-3c-store']],
    ['www.ebay.com/itm/167696609797', ['ebay', 'echo-mini', 'ebay-echo-mini-titanium-gold']],
    ['thehificat.com/products/fiio-snowsky-echo-mini', ['thehificat', 'echo-mini', 'thehificat-echo-mini']],
    ['store.hiby.com/products/hiby-r1', ['hiby', 'hiby-r1', 'hiby-r1-official']],
    ['store.shanling.com/q2-hi-fi-portable-player-pd151167338.html', ['shanling', 'shanling-q2', 'shanling-q2-official']],
    ['fosiaudio.com/products/dap-neo-mp3-player', ['fosi-audio', 'fosi-dap-neo', 'fosi-dap-neo-official']],
    ['www.hidizs.net/products/hidizs-ap30-music-boy-the-truly-wearable-palm-sized-hi-res-music-player', ['hidizs', 'hidizs-ap30', 'hidizs-ap30-official']],
  ]);
  const productNames = [...new Set([...retailerOffers.values()].map(([, product]) => product))];
  const communityRepos = ['echopod', 'rechord', 'q2-pod'];
  const projectRepos = ['gnarlyr', 'gnarlyr-desktop'];
  const screenshotCollections = new Map([['screens', 'firmware'], ['companion', 'companion']]);
  const themeActions = new Set(['details', 'preview', 'preview-retry', 'screenshots', 'companion', 'creator', 'creator-theme', 'remix-parent']);
  const galleryModes = new Set(['search', 'filter', 'browse']);
  const isHost = (host, domain) => host === domain || host.endsWith('.' + domain);
  const assetName = (value) => /^[a-z0-9][a-z0-9._-]{0,199}$/i.test(value);
  const controlName = (value) => typeof value === 'string' && /^[a-z0-9-]{1,60}$/.test(value);

  function languageCode(code) {
    const normalized = code.toLowerCase();
    const parts = normalized.match(/^([a-z]{2,3})(?:-([a-z]{2}))?$/);
    if (!parts) return 'custom';
    const [, language, region] = parts;
    try {
      const languages = new Intl.DisplayNames('en', { type: 'language', fallback: 'none' });
      const regions = new Intl.DisplayNames('en', { type: 'region', fallback: 'none' });
      if (languages.of(language) && (!region || regions.of(region.toUpperCase()))) return normalized;
    } catch { /* Missing locale data leaves the code in the generic bucket. */ }
    return 'custom';
  }

  function getDownload(url, asset) {
    const github = url.hostname === 'github.com';
    const release = github ? url.pathname.match(/^\/[^/]+\/[^/]+\/releases\/download\/([^/]+)\/[^/]+$/) : null;
    const archive = github && /^\/[^/]+\/[^/]+\/archive\/.+\.(?:zip|tar\.gz)$/i.test(url.pathname);
    const file = asset.toLowerCase();
    const source = archive || /(?:^|[-_])source\.(?:zip|tar\.gz)$/.test(file);
    if (!release && !source && !/^sha256sums$|\.(?:dmg|zip|exe|appimage|img|gtheme|pack)$/.test(file)) return null;

    let kind = 'other';
    let platform = 'all';
    if (file === 'sha256sums') kind = 'checksum';
    else if (file.endsWith('.img')) {
      kind = 'firmware';
      if (/^(?:echoecho|gnarlyr|gnrecho)\.img$/.test(file)) platform = 'echo';
      else if (/^(?:gnrm512|miniv898|gnrechomini(?:[-_]?512)?)\.img$/.test(file)) platform = 'echo-mini-512';
      else if (/^(?:gnrm8gb|hifiec89|gnrechomini[-_]?8gb)\.img$/.test(file)) platform = 'echo-mini-8gb';
      else if (/^(?:gnrneo|dp3_v898)\.img$/.test(file)) platform = 'fosi-neo';
    } else if (file.endsWith('.gtheme')) kind = 'theme';
    else if (/\.fnt(?:\.xz)?$/.test(file) || file === 'cjk.tbl') kind = 'music-font';
    else if (file.endsWith('.pack')) kind = 'language-pack';
    else if (source) kind = 'source';
    else if (/\.(?:dmg|exe|appimage)$/.test(file) || file.startsWith('gnarlyr-desktop-') ||
             release?.[1].startsWith('desktop-')) {
      kind = 'companion';
      platform = ['macos-arm64', 'windows-x64', 'linux-x86_64'].find((name) => file.includes(name)) || 'all';
    }

    const tag = release?.[1] || (archive && url.pathname.match(/\/archive\/refs\/tags\/([^/]+)\.(?:zip|tar\.gz)$/i)?.[1]);
    return { kind, asset, platform, version: tag && assetName(tag) ? tag : 'direct' };
  }

  function linkPlacement(link) {
    if (link.closest('footer')) return 'footer';
    if (link.closest('header')) return 'header';
    if (link.closest('[data-player-card]')) return 'player-card';
    if (link.closest('.buying-guide')) return 'buying-guide';
    // A player's buy box on its hub or the features page.
    if (link.closest('.buy-box')) return 'buy-box';
    if (link.closest('.switch-guide')) return 'firmware-guide';
    if (link.closest('#hardware-prices')) return 'price-list';
    if (link.closest('#player-price-row')) return 'comparison-matrix';
    if (link.closest('.home-hardware')) return 'home-player';
    if (routePath === '/comparison.html') return 'comparison';
    if (link.closest('#get-player')) return 'install-hardware';
    if (routePath === '/install.html') return 'install';
    if (link.closest('.hero')) return 'hero';
    if (link.closest('#install')) return 'home-install';
    if (routePath === '/hardware.html') return 'hardware';
    if (routePath === '/fonts.html') return 'fonts';
    return 'other';
  }

  function themeFields({ themeId, themeVersion, themeCreator } = {}) {
    if (typeof themeId !== 'string' || !/^[a-z0-9](?:[a-z0-9-]{0,62}[a-z0-9])?$/u.test(themeId)) return {};
    return {
      theme: themeId,
      ...(typeof themeVersion === 'string' && /^\d{1,5}\.\d{1,5}\.\d{1,5}$/u.test(themeVersion) && { themeVersion }),
      ...(validHandle(themeCreator) && { creator: themeCreator }),
    };
  }

  function themeInteraction(element) {
    if (page.url !== '/themes.html') return {};
    const fields = themeFields(element.closest('[data-theme-id]')?.dataset);
    const gallery = element.closest('#catalog-themes') || element.closest('#theme-preview');
    const placement = gallery ? 'gallery' : element.closest('.theme-showcase-block') ? 'example' : 'creator-profile';
    return {
      ...fields,
      ...(fields.theme && { placement }),
      ...(gallery && { galleryMode: galleryModes.has(gallery.dataset.mode) ? gallery.dataset.mode : 'browse' }),
    };
  }

  function trackThemeAction(element) {
    const { themeAction: action } = element.dataset;
    if (!themeActions.has(action)) return false;
    const fields = themeInteraction(element);
    if (!fields.theme) return false;
    send('theme_click', { ...fields, action });
    return true;
  }

  function getRetailer(url) {
    if (isHost(url.hostname, 'amazon.com')) return 'amazon';
    if (isHost(url.hostname, 'aliexpress.com') || isHost(url.hostname, 'aliexpress.us')) return 'aliexpress';
    return null;
  }

  function getOutbound(url) {
    const host = url.hostname;
    const [owner, repo, area] = url.pathname.toLowerCase().split('/').slice(1);
    if (isHost(host, 'venmo.com')) return { category: 'sponsor', destination: 'venmo' };
    if (isHost(host, 'fiio.com')) {
      return { category: 'fiio', destination: host === 'forum.fiio.com' ? 'fiio-forum' : 'fiio' };
    }
    if (isHost(host, 'podium-echo.online')) return { category: 'community', destination: 'podium' };
    if (host === 'brnomt.github.io' && owner === 'rechord') return { category: 'community', destination: 'rechord' };
    if (host === 'github.com') {
      if (owner === 'sponsors') return { category: 'sponsor', destination: 'github-sponsors' };
      if (communityRepos.includes(repo)) return { category: 'community', destination: repo };
      const category = area === 'releases' ? 'github-releases' : area === 'issues' ? 'github-issues' : 'github-source';
      return { category, destination: projectRepos.includes(repo) ? repo : undefined };
    }
    return { category: 'reference' };
  }

  function trackLink(link, event) {
    const url = new URL(link.href);
    if (url.protocol !== 'https:' && url.protocol !== 'http:') return;

    const sameOrigin = url.origin === location.origin;
    if (sameOrigin && siteActions.has(link.dataset.cta)) {
      const placement = routePath === '/firmware.html' && link.closest('.page-intro') ? 'features-intro' : linkPlacement(link);
      send('site_cta', { action: link.dataset.cta, placement });
      return;
    }

    const { galleryMode, ...theme } = themeInteraction(link);
    if ((galleryMode || theme.placement === 'example') && sameOrigin && url.pathname === '/studio.html') {
      send('theme_remix', { ...theme, ...(galleryMode && { mode: galleryMode }) });
      return;
    }

    if (link.closest('.language-picker a[hreflang]')) {
      const to = link.hreflang;
      const matchesLocale = to === 'en' ? allowedPaths.includes(url.pathname) &&
        /^\/(?:[^/]+\.html)?$/.test(url.pathname) : url.pathname === `/${to}/`;
      if (link.ariaCurrent !== 'page' && url.hostname === config.domain && localeCodes.includes(to) && matchesLocale) {
        const locale = page.url.split('/')[1];
        send('language_switch', { from: localeCodes.includes(locale) ? locale : 'en', to });
      }
      return;
    }

    const retailer = getRetailer(url);
    const path = url.pathname.toLowerCase().replace(/\/$/, '');
    const offerPath = retailer === 'amazon' ? path.match(/\/dp\/[^/]+$/)?.[0] || path : path;
    if (retailer === 'amazon' && path === '/s' && ['microsd', 'headphones', 'case'].includes(link.dataset.accessory)) {
      send('retailer_click', { retailer, placement: linkPlacement(link), product: link.dataset.accessory, offer: 'amazon-search' });
      return;
    }
    const listing = retailerOffers.get((retailer || url.hostname) + offerPath);
    if (listing) {
      const [store, product, offer] = listing;
      send('retailer_click', { retailer: store, placement: linkPlacement(link), product, offer });
      return;
    }
    if (retailer) {
      const product = productNames.find((name) => link.id === `buy-${name}` || path.split('/').includes(name));
      if (product) send('retailer_click', { retailer, placement: linkPlacement(link), product });
      return;
    }

    const asset = url.pathname.split('/').pop();
    if (assetName(asset)) {
      const download = getDownload(url, asset);
      if (download) {
        send('download', {
          ...download, placement: linkPlacement(link), ...(galleryMode && { galleryMode }),
          ...(theme.theme && download.kind === 'theme' && { ...theme, host: url.hostname }),
        });
        return;
      }
      if (link.closest('a.screen-image, a.desktop-shot') && /\.(?:png|jpe?g|webp|avif|gif)$/i.test(asset)) {
        if (event.button === 0 && !event.defaultPrevented && !event.metaKey && !event.ctrlKey && !event.shiftKey && !event.altKey) {
          const [, root, folder] = url.pathname.split('/');
          const collection = theme.theme ? 'themes' : root === 'assets' && screenshotCollections.get(folder);
          send('lightbox_open', { image: asset, collection: collection || 'other', ...theme, ...(galleryMode && { galleryMode }) });
        }
        return;
      }
    }

    if (url.hostname !== config.domain) {
      send('outbound_link', { ...getOutbound(url), host: url.hostname, placement: linkPlacement(link) });
    }
  }

  function trackClick(event) {
    const { target } = event;
    const link = target?.closest?.('a[href]');
    const isThemesPage = page.url === '/themes.html';
    const middleClick = isThemesPage && event.button === 1 && link?.closest('[data-theme-id]');
    if (event.button !== 0 && !middleClick) return;
    const themeAction = isThemesPage && target?.closest?.('[data-theme-action]');
    if (themeAction && trackThemeAction(themeAction)) return;
    const tab = target?.closest?.('[data-deck-tab]');
    if (tab) {
      const deck = tab.closest('[data-deck]')?.dataset.deck;
      if (controlName(tab.dataset.deckTab)) {
        send('preview_tab', { deck: deckNames.includes(deck) ? deck : 'deck', tab: tab.dataset.deckTab });
      }
      return;
    }
    const button = target?.closest?.('[data-copy]');
    if (button) {
      if (controlName(button.dataset.copy)) send('command_copy', { target: button.dataset.copy });
      return;
    }
    if (link) {
      try {
        trackLink(link, event);
      } catch { /* Malformed links must not interrupt a click. */ }
    }
  }
  document.addEventListener('click', trackClick, { capture: true, passive: true });
  if (page.url === '/themes.html') document.addEventListener('auxclick', trackClick, { capture: true, passive: true });

  if (routePath === '/comparison.html') {
    document.addEventListener('change', ({ target }) => {
      if (target?.tagName !== 'SELECT') return;
      const control = target.id === 'comparison-players' ? 'players' :
        target.id === 'comparison-priority' ? 'priority' : null;
      if (control && controlValues[control].includes(target.value)) {
        send('comparison_filter', { control, value: target.value });
      }
    });
  }

  if (page.url === '/languages.html') {
    document.addEventListener('gnarlyr:language-builder', ({ detail }) => {
      const { action, code } = detail || {};
      if ((action === 'load-starter' || action === 'download-pack') && typeof code === 'string' &&
          code.length >= 2 && code.length <= 8 && !/[^a-z0-9-]/i.test(code)) {
        send('language_builder', { action, code: languageCode(code) });
      }
    });
  }

  if (page.url === '/studio.html') {
    const formats = new Map([
      ['studio_export', new Set(['gtheme', 'source', 'showcase'])],
      ['theme_share', new Set(['link', 'companion', 'gallery'])],
    ]);
    document.addEventListener('gnarlyr:studio', ({ detail }) => {
      const { name, format } = detail || {};
      if (formats.get(name)?.has(format)) send(name, { format, ...themeFields(detail) });
    });
  }

  if (page.url === '/themes.html') {
    const previewControls = new Map([
      ['theme-preview-screen', ['screen', ['home', 'list', 'now_playing', 'settings', 'splash']]],
      ['theme-preview-orientation', ['orientation', ['landscape', 'portrait']]],
      ['theme-preview-mode', ['mode', ['cover', 'cassette', 'vu', 'spectrum']]],
    ]);
    document.addEventListener('change', ({ target }) => {
      const entry = target?.tagName === 'SELECT' && previewControls.get(target.id);
      if (!entry) return;
      const [control, values] = entry;
      if (!values.includes(target.value) || !target.closest('#theme-preview')) return;
      const fields = themeInteraction(target);
      if (fields.theme) send('theme_preview_control', { ...fields, control, value: target.value });
    });
    document.addEventListener('gnarlyr:theme-gallery-search', ({ detail }) => {
      const results = detail?.results;
      if (results === 'found' || results === 'empty') send('theme_search', { results });
    });
  }

  const pageview = send();
  if (page.url === '/' && window.top === window && !location.search && !location.hash) {
    void pageview?.then(async (response) => {
      if (!response?.ok || !trackingEnabled() || location.search || location.hash) return;
      const { cache } = await response.json();
      if (typeof cache !== 'string' || !cache || window.umami) return;

      // The official recorder reads the session cache from the tracker. Reuse the
      // existing pageview so loading it never generates a second pageview.
      window.umami = { getSession: () => ({ cache }) };
      const recorder = document.createElement('script');
      recorder.src = analyticsOrigin + '/recorder.js';
      recorder.dataset.websiteId = config.websiteId;
      recorder.referrerPolicy = 'no-referrer';
      document.head.append(recorder);
    }).catch(() => {});
  }
})();
