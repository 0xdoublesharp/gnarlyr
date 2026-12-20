(() => {
  const [table, formats] = document.querySelectorAll('.comparison-table');
  const playerSelect = document.querySelector('#comparison-players');
  const formatSelect = document.querySelector('#format-players');
  const playerApi = globalThis.gnarlyrPlayer;
  const prioritySelect = document.querySelector('#comparison-priority');
  const ranking = document.querySelector('.comparison-ranking');
  const list = ranking.querySelector('ol');
  const summary = ranking.querySelector('.comparison-score-summary');
  const setup = id => 'gnarlyr-' + id;
  const groups = {
    firmware: ['gnarlyr', 'stock', 'podium', 'echopod', 'recho'],
    echo: ['gnarlyr', 'stock', 'podium'],
    mini: ['gnarlyr', 'mini', 'echopod', 'recho'],
    neo: ['gnarlyr', 'fosi', 'echopod', 'y1'],
    rknano: ['gnarlyr', 'stock', 'podium', 'mini', 'echopod', 'recho', 'nano', 'fosi', 'ap30'],
    y1: ['y1', 'y1rock'],
    rockbox: ['gnarlyr', 'y1rock', 'f20'],
    hardware: ['gnarlyr', 'mini', 'hiby', 'q2', 'fosi', 'disc', 'y1', 'f20', 'pura', 'tangara'],
  };
  // The view a visitor sees first. Keep it to a named preset of five setups or fewer.
  const defaultPreset = 'firmware';
  const defaultWeight = 'even';
  const minimumPlayers = 2;
  const weights = [...prioritySelect.options].map(option => option.value);
  const alphaSpecs = {
    transfers: ['optional auto rescan', 'Prepare one library and its covers in Companion, or let the player scan both drives. Turn off Auto rescan to choose when it checks for changes.', 'docs.html#combined-library', 'Combined library'],
    browse: ['genres by album or artist', 'Browse a genre by album or artist. Search ignores accents and letter case. Save a filter or open a Smart List to revisit your favorites.', 'docs.html#smart-lists', 'Library and Smart Lists'],
    playlists: ['74/80 min MixCDs · M3U8 export',
      'Reorder songs, make a two-sided tape, or finalize a MixCD with gapless playback or two-second pauses. Export a plain mix as M3U8 when its songs are on one drive.',
      'docs.html#tapes', 'Mixtapes and MixCDs'],
    headphones: ['fine wired volume', 'Save trim, balance and a volume limit in each profile. You can also set crossfeed per profile and adjust wired volume in half steps.', 'docs.html#sound', 'Headphone settings'],
    language: ['right-to-left menus', 'English, German, Spanish, French, Japanese, Portuguese and Simplified Chinese are built in. Add language packs and extra fonts for other scripts. Arabic and Hebrew packs use right-to-left menus.', 'docs.html#languages', 'Language and font settings'],
  };
  const alphaCodecs = {
    qoa: 'Mono and stereo files with a declared sample count and a fixed sample rate.',
    m3u: 'Export plain mixes as M3U8 from a single drive.',
  };
  const priceOf = player => table.querySelector(`#player-price-row [data-player="${player}"] summary`)?.textContent;
  // First-install wording follows the target's stockInstallVerified and stockInstallAlpha flags.
  const neoTarget = playerApi?.getTargetProfile?.('fosi-neo');
  const neoStock = neoTarget?.stockInstallFile || 'DP3_V898.IMG';
  const neoUpdate = neoTarget?.primaryAsset || 'GNRNEO.IMG';
  const neoInstall = neoTarget?.stockInstallVerified
    ? `Use ${neoStock} on Fosi firmware and ${neoUpdate} to update Gnarlyr. Copy the image to internal storage and eject.`
    : neoTarget?.stockInstallAlpha === false
      ? `Use ${neoUpdate} to update Gnarlyr. A first install from Fosi firmware isn’t available yet.`
      : `A first install with ${neoStock} on Fosi firmware is an unverified Early Preview step. Use ${neoUpdate} to update Gnarlyr. Copy the image to internal storage and eject.`;
  const screen = (id, fallback) => playerApi?.getProfile(id)?.screen?.label || fallback;
  const alphaViews = (id, size, deck) => [
    screen(id, size) + ' · ' + deck + ' · screen transitions · animated themes',
    `Choose Cover, Cover (Full), ${deck}, VU or Spectrum. Customize Home, the status bar and screen transitions. Themes can animate startup and shutdown.`,
    'docs.html#playing-styles', 'Player views',
  ];
  const devices = {
    echo: { heading: 'ECHO', slug: 'echo', preset: 'echo' },
    'echo-mini': {
      heading: 'ECHO MINI', slug: 'echo-mini', preset: 'mini',
      codecs: {
        ...alphaCodecs,
        dsd: 'Mono or stereo DSD64 also converts to 88.2 kHz PCM.',
        'usb-dac': 'USB audio bypasses software EQ. PCM input only.',
      },
      specs: {
        ...alphaSpecs,
        views: alphaViews('echo-mini', '320 × 170', 'Cassette'),
        eq: ['stereo width', 'Import AutoEQ or Equalizer APO curves and save eight presets. The MINI uses software EQ for local playback. USB DAC mode bypasses it.', 'docs.html#sound', 'ECHO MINI sound settings'],
        price: [priceOf('mini') || '512 MB or 8 GB', 'The Amazon listing is for the 8 GB MINI. Choose a build to match the internal storage.', 'players.html#echo-mini', 'Choose your MINI'],
        formats: ['DSD64 as PCM · QOA', 'Uncompressed DSD64 plays as 88.2 kHz PCM on the ECHO MINI. QOA files play too.', 'docs.html#music', 'Player guide'],
        install: ['choose 512 MB or 8 GB', 'Match the first-install image to the internal storage, then copy it to the ECHO MINI drive and eject.', 'install.html#choose-player', 'Select your MINI edition'],
        restore: ['512 MB file restore · 8 GB recovery tools', 'The 512 MB model can restore FiiO firmware by USB file copy. The 8 GB model needs separate recovery tools or FiiO support.', 'recovery.html#choose-player', 'ECHO MINI recovery guide', 3],
        battery: ['', 'Check the estimated time left and choose Charge & play to listen while the ECHO MINI charges over USB.', 'docs.html#power', 'ECHO MINI power settings'],
        'usb-dac': ['PCM only', 'USB audio bypasses software EQ. Play sends play/pause to the computer. The volume buttons adjust the player. UAC1 supports 16- or 24-bit PCM at 44.1 or 48 kHz.', 'docs.html#usb-dac-audio', 'ECHO MINI USB audio guide'],
        controls: ['8 tap/hold mappings · jumps & preview seek · configurable button combinations', 'Remap Play, Menu and both volume buttons. Hold Power and press a volume button to skip tracks while locked. The MINI does not support inline headset remotes.', 'docs.html', 'ECHO MINI player guide'],
        jacks: ['3.5 mm single-ended · 4.4 mm balanced', 'The ECHO MINI has both wired headphone outputs.', 'hardware.html#compatibility', 'ECHO MINI audio hardware'],
      },
    },
    'fosi-neo': {
      heading: 'DAP Neo', slug: 'fosi-dap-neo', preset: 'neo',
      codecs: {
        ...alphaCodecs,
        bluetooth: playerApi?.getProfile('fosi-neo')?.hardware?.bluetooth || 'SBC (experimental)',
      },
      specs: {
        ...alphaSpecs,
        views: alphaViews('fosi-neo', '320 × 240', 'Reel-to-reel'),
        eq: ['hardware EQ · stereo width', 'Import AutoEQ or Equalizer APO curves and save eight presets. The CS43198 can apply compatible curves of up to three filters through 176.4 kHz. Other local PCM curves use software EQ.', 'docs.html#sound', 'DAP Neo sound settings'],
        price: [priceOf('fosi') || 'DAP Neo', 'Ships with Fosi firmware. Gnarlyr installs separately and is free.', 'install.html#fosi-neo', 'Check compatibility'],
        formats: ['DSD64 via DoP64 · QOA', 'DSD64 can play as DoP64 through the 3.5 mm output with processing bypassed. QOA files play too.', 'docs.html#music', 'Player guide'],
        install: ['', neoInstall, 'install.html#fosi-neo', 'DAP Neo install guide'],
        restore: ['Stock DP3_V162.IMG copy', 'Copy the verified stock image to internal storage on a working DAP Neo. Contact Fosi Audio support if the internal drive is unavailable.', 'recovery.html#fosi-neo', 'DAP Neo recovery guide', 2],
        'usb-dac': ['DoP64 · hardware EQ', 'The single CS43198 applies compatible hardware EQ to PCM up to 176.4 kHz. Tap Center to send play/pause, hold Center for the DAC menu, and use the wheel or Vol± for volume.', 'docs.html#usb-dac-audio', 'DAP Neo USB audio guide'],
        controls: ['scroll wheel · Center + Vol± to skip · Power + wheel to seek · configurable button combinations · inline remote', 'Turn the wheel to browse and press Center to select. Hold Vol− and turn left to go back. Wheel acceleration, the wheel indicator and Back hints are optional.', 'docs.html', 'DAP Neo player guide'],
        bluetooth: ['SBC output (experimental) · separate volume · 6 saved devices · Center to reconnect', 'Pair headphones or a speaker in Settings → Connections → Bluetooth. Press Center to reconnect the last device.', 'docs.html#usb', 'Bluetooth headphones'],
        jacks: ['3.5 mm single-ended · no balanced jack', 'The single CS43198 DAC feeds the 3.5 mm headphone jack.', 'hardware.html#fosi-neo-hardware', 'DAP Neo audio hardware', 2],
      },
    },
  };
  // Features that change on a player's other tracks, keyed by player and track.
  const trackFeatures = {
    echo: {
      '1.1': {
        codecs: alphaCodecs,
        specs: {
          ...alphaSpecs,
          views: alphaViews('echo', '480 × 222', 'Cassette'),
          eq: ['hardware EQ · stereo width', 'Use the ECHO’s hardware EQ for compatible curves or adjust stereo width in software.', 'docs.html#sound', 'ECHO sound settings'],
          formats: ['DSD64 via DoP64 · QOA', 'Play QOA files or send DSD64 over PCM to the wired DACs.', 'docs.html#music', 'Player guide'],
          controls: ['8 tap/hold mappings · jumps & preview seek · configurable button combinations · inline remote', 'Remap individual buttons and combinations, or use a compatible inline remote.', 'docs.html', 'ECHO player guide'],
        },
      },
    },
  };
  // The static ECHO cells supply shared features and the no-script fallback.
  // Give each setup, including each extra track, its own cells before indexing ratings, links and filters.
  const tracks = playerApi?.config?.tracks || {};
  const variants = { ...devices };
  const models = [];
  for (const [id, device] of Object.entries(devices)) {
    const profile = playerApi?.getProfile(id);
    models.push(id);
    for (const track of profile?.tracks || []) {
      const features = trackFeatures[id]?.[track];
      const channel = tracks[track]?.channel;
      if (track === profile.defaultTrack || !features || !channel) continue;
      // The id doubles as the track's install anchor, such as #echo-alpha.
      const variant = id + '-' + channel;
      const heading = device.heading + ' ' + tracks[track].label;
      variants[variant] = {
        ...device, player: id, track, heading, codecs: features.codecs,
        specs: {
          ...features.specs,
          install: ['guided Companion install', `Select the ${tracks[track].label.toLowerCase()} in Companion’s Nightly channel or download it for USB installation.`, 'install.html#' + profile.defaultTarget + '-' + channel, heading],
        },
        // Until the track publishes a build there is nothing to download.
        upcomingInstall: [`No ${heading} download yet. Watch the releases page for the first build, or build it from source.`, 'build.html', 'Build guide'],
      };
      models.push(variant);
      groups[id + '-versions'] = [...(groups[id + '-versions'] || [setup(id)]), setup(variant)];
    }
  }
  const setupIds = models.map(setup);
  const brand = table.querySelector('thead [data-player="gnarlyr"]').firstChild.textContent;
  const setupName = id => brand + ' · ' + variants[id].heading;

  function versionLabel(id) {
    const version = document.createElement('small');
    version.setAttribute('data-setup-version', id);
    return version;
  }

  function displayVersions() {
    const releases = globalThis.gnarlyrReleases;
    const label = release => release && (releases.formatReleaseLabel?.(release) || release.tag);
    for (const id of models) {
      const profile = playerApi?.getProfile(variants[id].player || id);
      const info = releases?.get(profile?.defaultTarget || id);
      const stable = tracks[variants[id].track || profile?.defaultTrack]?.channel === 'stable';
      const version = label(stable ? info?.stable : info?.prerelease) || info?.upcoming?.label || label(info?.primary);
      for (const label of document.querySelectorAll('[data-setup-version="' + id + '"]')) {
        label.textContent = version || '';
      }
    }
  }

  const playerGuide = /(?:^|\/)((?:docs|hardware|recovery|install)\.html(?:#.*)?)$/;
  function renderSpec(cell, spec, slug) {
    const [label, description, path, source, points] = spec;
    const details = cell.querySelector('details');
    const summary = document.createElement('summary');
    if (points !== undefined) cell.dataset.score = String(points);
    if (cell.dataset.score !== undefined) {
      const badge = document.createElement('span');
      const score = cell.dataset.score;
      badge.className = score === '0' ? 'comparison-no' : 'comparison-score';
      badge.setAttribute('aria-label', score + ' out of 4');
      badge.textContent = score === '0' ? '×' : score;
      summary.append(badge);
    }
    const feature = document.createElement('span');
    const shared = details.querySelector('[data-shared]')?.textContent;
    feature.textContent = [shared, label].filter(Boolean).join(' · ');
    summary.append(feature);
    const copy = document.createElement('p');
    copy.textContent = description;
    const sources = document.createElement('p');
    sources.className = 'comparison-sources';
    const link = document.createElement('a');
    const prefix = playerGuide.test(path) ? '/' + slug + '/' : '/';
    link.setAttribute('href', /^https?:$/i.test(location.protocol) ? prefix + path : path);
    link.textContent = source;
    sources.append(link);
    details.replaceChildren(summary, copy, sources);
  }

  const released = profile => globalThis.gnarlyrReleases?.hasRelease?.(profile.player, profile.track) ?? false;

  // A track's install cell offers its download once the track has a release, and the releases
  // page and build guide until then. Only the explanation changes, so the term index holds.
  function renderTrackInstall(cell, id) {
    const profile = variants[id];
    const ready = released(profile);
    if (cell.dataset.released === String(ready)) return;
    cell.dataset.released = String(ready);
    const [, copy, sources] = cell.querySelector('details').children;
    const [description, path, source] = ready ? profile.specs.install.slice(1) : profile.upcomingInstall;
    copy.textContent = description;
    const slug = playerApi?.getProfile(profile.player)?.slug || profile.slug;
    const link = document.createElement('a');
    const prefix = playerGuide.test(path) ? '/' + slug + '/' : '/';
    link.setAttribute('href', /^https?:$/i.test(location.protocol) ? prefix + path : path);
    link.textContent = source;
    const links = [link];
    const releasesUrl = playerApi?.config?.releasesUrl;
    if (!ready && releasesUrl) {
      const watch = document.createElement('a');
      watch.setAttribute('href', releasesUrl);
      watch.textContent = 'Watch releases ↗';
      links.unshift(watch, ' · ');
    }
    sources.replaceChildren(...links);
  }

  function configureCell(cell, id) {
    const profile = variants[id];
    const player = playerApi?.getProfile(profile.player || id);
    const slug = player?.slug || profile.slug;
    cell.dataset.player = setup(id);
    if (cell.localName === 'th') {
      cell.replaceChildren(setupName(id), versionLabel(id));
      return;
    }
    const mobileName = cell.querySelector('.comparison-player-name');
    if (mobileName) mobileName.textContent = setupName(id);
    const key = cell.getAttribute('data-gnarlyr-spec');
    const spec = profile.specs?.[key];
    const codec = profile.codecs?.[cell.getAttribute('data-gnarlyr-format')];
    if (spec) renderSpec(cell, spec, slug);
    if (key === 'install' && profile.track) renderTrackInstall(cell, id);
    else if (codec) cell.querySelector('[data-variant]').textContent = codec;
    else if (/^https?:$/i.test(location.protocol)) {
      // Copies of common rows must point at the guide for their own column,
      // including when the visitor starts on a different player's route.
      for (const link of cell.querySelectorAll('a[href]')) {
        const path = link.getAttribute('href');
        const guide = path.match(playerGuide);
        if (guide) link.setAttribute('href', '/' + slug + '/' + guide[1]);
      }
    }
    if (key !== 'price') return;
    const retailer = cell.querySelector('.comparison-price-link');
    const offer = player?.shop;
    retailer.hidden = !offer || !player.targets.includes(offer.target);
    if (retailer.hidden) delete retailer.dataset.shopFor;
    else retailer.dataset.shopFor = offer.target;
    retailer.setAttribute('href', retailer.hidden ? '#hardware-prices' : offer.url);
    const target = playerApi?.getTargetProfile?.(offer?.target);
    retailer.setAttribute('aria-label', 'Buy on Amazon (' + (target?.name || player?.name || profile.heading) + ')');
    if (offer && offer.target !== player.defaultTarget) retailer.textContent = offer.label;
  }

  // Index each capability once. A different score or explanation alone should
  // never paint all the shared features in a cell as different.
  const varyingTerms = [];
  function indexTerms(cells) {
    const terms = new Map();
    for (const cell of cells) {
      const summary = cell.querySelector('summary');
      const label = summary ? [...summary.children].at(-1) : cell.querySelector('[data-variant]');
      if (!label || !label.textContent) continue;
      const parts = label.textContent.split(' · ');
      label.replaceChildren();
      for (const [index, text] of parts.entries()) {
        if (index) label.append(' · ');
        const part = document.createElement('span');
        part.textContent = text;
        label.append(part);
        if (!terms.has(text)) terms.set(text, new Map());
        terms.get(text).set(cell.dataset.player, part);
      }
    }
    for (const matches of terms.values()) {
      if (matches.size < cells.length) varyingTerms.push(matches);
    }
  }

  for (const matrix of [table, formats]) {
    for (const template of matrix.querySelectorAll('[data-player="gnarlyr"]')) {
      const cells = models.map(id => id === 'echo' ? template : template.cloneNode(true));
      template.after(...cells.slice(1));
      cells.forEach((cell, i) => configureCell(cell, models[i]));
      if (template.hasAttribute('data-gnarlyr-spec') || template.hasAttribute('data-gnarlyr-format')) indexTerms(cells);
    }
  }
  document.addEventListener('gnarlyr:releases-updated', () => {
    displayVersions();
    for (const id of models.filter(model => variants[model].track)) {
      for (const cell of table.querySelectorAll(`[data-gnarlyr-spec="install"][data-player="${setup(id)}"]`)) renderTrackInstall(cell, id);
    }
  });
  groups.gnarlyr = Object.keys(devices).map(setup);

  const names = new Map([...table.querySelectorAll('thead [data-player]')].map(heading => [
    heading.dataset.player, heading.firstChild.textContent,
  ]));
  const allPlayers = [...names.keys()];
  const rows = [...table.querySelectorAll('tbody tr')].filter(row => row.querySelector('[data-score]')).map(row => ({
    group: row.parentElement.dataset.group,
    cells: new Map([...row.querySelectorAll('[data-score]')].map(cell => [cell.dataset.player, cell])),
  }));
  const deviceForPreset = preset => Object.keys(devices).find(id => devices[id].preset === preset);
  let device = 'echo';

  function selectDevice(value) {
    const normalized = playerApi?.normalize?.(value) || value;
    return Object.hasOwn(devices, normalized) ? normalized
      : Object.keys(devices).find(id => (playerApi?.getProfile?.(id)?.slug || devices[id].slug) === value);
  }

  // Older custom links use "gnarlyr" for whichever device the link selected.
  const resolveSetup = player => player === 'gnarlyr' ? setup(device) : player;
  const members = preset => groups[preset].map(resolveSetup);
  let selected;
  let differencesOnly;
  const shortcut = document.querySelector('.compare-gnarlyr');
  const differences = [...document.querySelectorAll('.comparison-differences input')];
  const comparedGroups = [table, formats].flatMap(matrix => [...matrix.querySelectorAll('tbody')].map(group => ({
    group,
    rows: [...group.querySelectorAll('tr')].filter(row => row.querySelector('td')).map(row => ({
      row,
      values: new Map([...row.querySelectorAll('td[data-player]')].map(cell => {
        const label = cell.querySelector('summary')?.textContent || [...cell.childNodes]
          .filter(node => !node.classList?.contains('comparison-player-name'))
          .map(node => node.textContent).join('');
        return [cell.dataset.player, (cell.dataset.score || '') + ':' + label.trim()];
      })),
    })),
  })));

  const presetFor = players => {
    if (players.size === allPlayers.length) return 'all';
    const match = Object.entries(groups).find(([preset, members]) => {
      const model = deviceForPreset(preset);
      if (model && model !== device) return false;
      return members.length === players.size && members.every(player => players.has(resolveSetup(player)));
    });
    return match ? match[0] : 'custom';
  };

  // Shared links keep the view in the query string: compare names a preset, show lists other
  // selections in table order, and weight names a priority. Include even the
  // default model and preset so the recipient's saved player can't change the result.
  function readAddress() {
    const query = new URLSearchParams(location.search);
    const shown = new Set((query.get('show') ?? '').split(/[\s,]+/).map(resolveSetup).filter(player => names.has(player)));
    const preset = query.get('compare');
    differencesOnly = query.get('differences') === '1';
    if (shown.size >= minimumPlayers || (preset === 'custom' && query.has('show'))) selected = shown;
    else if (preset === 'all') selected = new Set(allPlayers);
    else selected = new Set(members(Object.hasOwn(groups, preset) ? preset : defaultPreset));
    const weight = query.get('weight');
    prioritySelect.value = weights.includes(weight) ? weight : defaultWeight;
  }

  function viewAddress(preset = presetFor(selected)) {
    const url = new URL(location.href);
    const query = url.searchParams;
    if (routed !== device) query.set('player', device);
    else query.delete('player');
    for (const key of ['compare', 'show', 'weight', 'differences']) query.delete(key);
    if (preset === 'custom') {
      // Keep a half-finished selection on reload without changing how old, invalid links fall back.
      if (selected.size < minimumPlayers) query.set('compare', 'custom');
      const keys = allPlayers.filter(player => selected.has(player));
      query.set('show', keys.map(player => player === setup(device) ? 'gnarlyr' : player).join(','));
    } else query.set('compare', preset);
    if (prioritySelect.value !== defaultWeight) query.set('weight', prioritySelect.value);
    if (differencesOnly) query.set('differences', '1');
    url.search = query.toString().replaceAll('%2C', ',');
    return url;
  }

  function writeAddress() {
    const url = viewAddress();
    if (url.href === location.href) return;
    try {
      history.replaceState(history.state, '', url);
    } catch { /* The view still changes if the browser declines to update the address. */ }
  }

  const checkboxes = [];
  const pickerCounts = [];
  function pickerAction(className, text, players) {
    const button = document.createElement('button');
    button.type = 'button';
    button.className = className;
    button.textContent = text;
    button.addEventListener('click', () => {
      selected = new Set(players);
      update();
    });
    return button;
  }

  for (const [index, controls] of [...document.querySelectorAll('.comparison-controls')].entries()) {
    const select = controls.querySelector('select[id$="-players"]');
    if (!select) continue;
    const custom = new Option('Custom selection', 'custom');
    custom.disabled = custom.hidden = true;
    select.add(custom);
    const picker = document.createElement('fieldset');
    picker.className = 'comparison-picker';
    const legend = document.createElement('legend');
    const count = document.createElement('span');
    if (index === 0) count.setAttribute('role', 'status');
    legend.append('Choose players ', count);
    pickerCounts.push(count);
    const actions = document.createElement('div');
    actions.className = 'comparison-picker-actions';
    actions.append(pickerAction('comparison-builds', brand + ' on all players', groups.gnarlyr),
      pickerAction('comparison-clear', 'Clear', []));
    const builds = document.createElement('div');
    builds.className = 'comparison-models';
    const others = document.createElement('div');
    others.className = 'comparison-others';
    picker.append(legend, actions, builds, others);
    for (const player of allPlayers) {
      const label = document.createElement('label');
      const input = document.createElement('input');
      input.type = 'checkbox';
      input.value = player;
      input.id = `players-${index}-${player}`;
      label.htmlFor = input.id;
      label.append(input, names.get(player));
      if (['stock', 'mini', 'fosi'].includes(player)) label.append(' (stock)');
      const model = models.find(id => setup(id) === player);
      if (model) label.append(versionLabel(model));
      (model ? builds : others).append(label);
      checkboxes.push(input);
    }
    controls.prepend(picker);
  }

  function render() {
    const players = allPlayers.filter(player => selected.has(player));
    const ready = players.length >= minimumPlayers;
    if (shortcut) {
      const url = viewAddress('gnarlyr');
      url.hash = 'feature-matrix';
      shortcut.href = url.href;
    }
    for (const input of differences) input.checked = differencesOnly;
    const countText = ready ? players.length + ' selected' : players.length ? 'Pick one more' : 'Pick two or more';
    for (const count of pickerCounts) count.textContent = countText;
    playerSelect.value = formatSelect.value = presetFor(selected);
    for (const input of checkboxes) input.checked = selected.has(input.value);
    ranking.hidden = copyLink.disabled = !ready;
    for (const note of document.querySelectorAll('.comparison-note')) note.hidden = !ready;
    for (const matrix of [table, formats]) matrix.closest('.comparison-frame').hidden = !ready;
    if (!ready) {
      displayVersions();
      return;
    }
    const builds = setupIds.filter(player => selected.has(player));
    for (const terms of varyingTerms) {
      const differs = builds.length > 1 && builds.some(player => !terms.has(player));
      for (const [player, part] of terms) part.classList.toggle('comparison-delta', differs && selected.has(player));
    }
    for (const { group, rows } of comparedGroups) {
      for (const { row, values } of rows) {
        row.hidden = differencesOnly && players.every(player => values.get(player) === values.get(players[0]));
      }
      group.hidden = rows.length > 0 && rows.every(({ row }) => row.hidden);
    }
    const wide = players.length > 8;
    for (const matrix of [table, formats]) {
      const frame = matrix.closest('.comparison-frame');
      frame.classList.toggle('comparison-wide', wide);
      frame.tabIndex = wide ? 0 : -1;
      matrix.style.setProperty('--comparison-columns', players.length);
      for (const cell of matrix.querySelectorAll('[data-player]')) {
        cell.hidden = !players.includes(cell.dataset.player);
      }
      for (const divider of matrix.querySelectorAll('th[scope="rowgroup"]')) {
        divider.colSpan = players.length + 1;
      }
    }

    const shared = rows.filter(row => players.every(player => {
      const score = row.cells.get(player)?.dataset.score;
      return score !== undefined && score !== 'unknown';
    }));
    const weights = shared.map(row => row.group === prioritySelect.value ? 3 : 1);
    const possible = weights.reduce((total, weight) => total + 4 * weight, 0);
    const results = players.map(player => {
      const points = shared.reduce((total, row, i) => total + Number(row.cells.get(player).dataset.score) * weights[i], 0);
      return { player, score: possible ? Math.round(100 * points / possible) : 0 };
    }).sort((left, right) => right.score - left.score);

    let rank;
    list.replaceChildren(...results.map(({ player, score }, i) => {
      if (i === 0 || score !== results[i - 1].score) rank = i + 1;
      const entry = document.createElement('li');
      entry.value = rank;
      const name = document.createElement('span');
      name.textContent = names.get(player);
      const model = models.find(id => setup(id) === player);
      if (model) name.append(versionLabel(model));
      const bar = document.createElement('progress');
      bar.max = 100;
      bar.value = score;
      bar.setAttribute('aria-hidden', 'true');
      const value = document.createElement('strong');
      value.textContent = `${score}/100`;
      entry.append(name, bar, value);
      if (model) entry.classList.add('comparison-highlight');
      return entry;
    }));
    displayVersions();
    summary.textContent = `${shared.length} of ${rows.length} scored features have a rating for every setup in this view.`;
  }

  const copyLink = document.querySelector('#comparison-copy-link');
  const copyLabel = copyLink.querySelector('span');
  const copyText = copyLabel.textContent;
  const copyAction = copyLink.getAttribute('aria-label');
  const linkField = document.querySelector('#comparison-link');
  const linkStatus = document.querySelector('#comparison-copy-link-status');
  let copyReset;

  function resetCopy() {
    clearTimeout(copyReset);
    copyLabel.textContent = copyText;
    copyLink.setAttribute('aria-label', copyAction);
    linkStatus.textContent = '';
  }

  copyLink.addEventListener('click', async () => {
    resetCopy();
    linkField.value = viewAddress().href;
    try {
      await navigator.clipboard.writeText(linkField.value);
      linkField.hidden = true;
      copyLabel.textContent = 'Copied';
      copyLink.setAttribute('aria-label', copyAction.replace(/^Copy /, 'Copied ') + '. Copy again.');
      linkStatus.textContent = copyAction.replace(/^Copy /, 'Copied ') + '.';
    } catch {
      linkField.hidden = false;
      linkField.focus();
      linkField.select();
      linkStatus.textContent = 'The link is selected. Copy it to share.';
    }
    copyReset = setTimeout(resetCopy, linkField.hidden ? 2500 : 8000);
  });

  function update() {
    render();
    writeAddress();
    // A copied or selected link no longer matches the new view.
    linkField.hidden = true;
    resetCopy();
  }

  for (const select of [playerSelect, formatSelect]) {
    select.addEventListener('change', () => {
      const model = deviceForPreset(select.value);
      if (model && model !== device) {
        changeDevice(model);
        return;
      }
      selected = new Set(Object.hasOwn(groups, select.value) ? members(select.value) : allPlayers);
      update();
    });
  }
  for (const input of checkboxes) {
    input.addEventListener('change', () => {
      if (input.checked) selected.add(input.value);
      else selected.delete(input.value);
      update();
    });
  }
  prioritySelect.addEventListener('change', update);
  for (const input of differences) {
    input.addEventListener('change', () => {
      differencesOnly = input.checked;
      update();
    });
  }
  const query = new URLSearchParams(location.search);
  const routed = selectDevice(location.pathname.split('/')[1]);
  let stored;
  try { stored = selectDevice(localStorage.getItem('gnarlyr.player')); } catch { /* Storage is optional. */ }
  const fromQuery = selectDevice(query.get('player'));
  const current = selectDevice(playerApi?.get?.());
  // Older shared links encoded only the preset.
  device = fromQuery || routed || deviceForPreset(query.get('compare')) || current || stored || 'echo';
  if (current && current !== device) playerApi.set(device, { notify: false });
  readAddress();
  const funnelPreset = !query.has('compare') && !query.has('show') && (routed || fromQuery || stored);
  if (funnelPreset) selected = new Set(members(devices[device].preset));
  render();
  if (funnelPreset && !routed) writeAddress();

  function onDeviceChange(value) {
    const next = selectDevice(value);
    if (!next || device === next) return;
    device = next;
    selected = new Set(members(devices[next].preset));
    update();
  }

  function changeDevice(model) {
    if (playerApi) playerApi.set(model, { navigate: true });
    else onDeviceChange(model);
  }
  document.addEventListener('gnarlyr:playerchange', event => onDeviceChange(event.detail.player));
  for (const controls of document.querySelectorAll('.comparison-controls')) controls.hidden = false;
})();
