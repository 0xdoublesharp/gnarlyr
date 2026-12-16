(() => {
  const [table, formats] = document.querySelectorAll('.comparison-table');
  const playerSelect = document.querySelector('#comparison-players');
  const formatSelect = document.querySelector('#format-players');
  const playerApi = globalThis.gnarlyrPlayer;
  const prioritySelect = document.querySelector('#comparison-priority');
  const ranking = document.querySelector('.comparison-ranking');
  const list = ranking.querySelector('ol');
  const summary = ranking.querySelector('.comparison-score-summary');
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
    playlists: ['Mixtapes · C60/C90 tapes · 74/80 min MixCDs · M3U/M3U8 · Favorite Tracks',
      'Save a two-sided tape or build a MixCD with gapless playback or two-second gaps. You can reorder songs, finalize a disc, and import playlists.',
      'docs.html#tapes', 'Mixtapes and MixCDs'],
    language: ['3 text sizes · landscape & both portraits · custom language and font packs',
      'Add language packs and load an extra font for scripts including Korean, Traditional Chinese, Thai and Georgian.',
      'docs.html#languages', 'Language and font settings'],
    cover: ['Cover Flow · Cover (Full) · artist albums by year · embedded or folder art · album favorites · initials fallback',
      'Browse albums by cover, use full-height artwork in Now Playing, and mark albums as favorites. Missing covers show the album initials.',
      'docs.html#playing-styles', 'Now Playing views'],
  };
  const priceOf = player => table.querySelector(`#player-price-row [data-player="${player}"] summary`)?.textContent;
  const devices = {
    echo: { heading: 'ECHO', slug: 'echo', preset: 'echo' },
    'echo-mini': {
      heading: 'ECHO MINI', slug: 'echo-mini', preset: 'mini',
      codecs: {
        dsd: 'Uncompressed DSF/DFF. DSD64 plays as 88.2 kHz PCM on the dual CS43131 DACs.',
        'usb-dac': 'UAC2 accepts stereo PCM up to 192 kHz at 32 bits. UAC1 accepts 16- or 24-bit PCM at 44.1 or 48 kHz.',
      },
      specs: {
        ...alphaSpecs,
        views: ['320 × 170 · cassette view · custom themes', 'Choose Cover, Cover (Full), Cassette, VU or Spectrum. The compact layout uses the MINI display and front buttons.', 'docs.html#playing-styles', 'ECHO MINI player views'],
        eq: ['10-band EQ · 10-filter PEQ · software EQ · stereo width', 'Import AutoEQ or Equalizer APO curves and save eight presets. The MINI processes EQ in software for local playback. USB DAC mode bypasses it.', 'docs.html#sound', 'ECHO MINI sound settings'],
        bluetooth: ['SBC output · separate volume · 6 saved devices · Play to reconnect', 'Send SBC audio to headphones or speakers. Press Play to reconnect to your last device.', 'docs.html#usb-dac-audio', 'Connections guide', 2],
        price: [priceOf('mini') || '512 MB or 8 GB', 'The Amazon listing is for the 8 GB MINI. Choose a build to match the internal storage.', 'players.html#echo-mini', 'Choose your MINI'],
        formats: ['FLAC, MP3, WAV, AIFF, AAC-LC, ALAC, Vorbis, Opus, APE, WMA Standard, and DSF/DFF · DSD64 as PCM', 'Uncompressed DSD64 plays as 88.2 kHz PCM on the ECHO MINI.', 'docs.html#music', 'Player guide', 3],
        install: ['USB copy · choose 512 MB or 8 GB', 'Match the firmware to your MINI’s internal storage.', 'install.html#choose-player', 'Select your MINI edition'],
        restore: ['512 MB file restore · 8 GB recovery tools', 'The 512 MB model can restore FiiO firmware by USB file copy. The 8 GB model needs separate recovery tools or FiiO support.', 'recovery.html#choose-player', 'ECHO MINI recovery guide', 3],
        battery: ['Time left · charge and play', 'Check the estimated time left and choose Charge & play to listen while the ECHO MINI charges over USB.', 'docs.html#power', 'ECHO MINI power settings'],
        'usb-dac': ['UAC2 up to 192 kHz/32-bit PCM · UAC1 fallback · media keys', 'USB audio bypasses software EQ. Play sends play/pause to the computer. Hold a volume button to skip tracks. UAC1 supports 16- or 24-bit PCM at 44.1 or 48 kHz.', 'docs.html#usb-dac-audio', 'ECHO MINI USB audio guide', 4],
        headphones: ['4 profiles · crossfeed · 3 gain levels · 5 DAC filters · safe start volume', 'Dual CS43131 DACs serve the single-ended and balanced headphone jacks.', 'hardware.html#compatibility', 'ECHO MINI audio hardware', 4],
        controls: ['8 tap/hold mappings · skip while locked · jumps & preview seek', 'The five front buttons and Power key provide playback shortcuts and configurable tap and hold actions.', 'docs.html', 'ECHO MINI player guide', 4],
        jacks: ['3.5 mm single-ended · 4.4 mm balanced', 'The ECHO MINI has both wired headphone outputs.', 'hardware.html#compatibility', 'ECHO MINI audio hardware', 4],
      },
    },
    'fosi-neo': {
      heading: 'DAP Neo', slug: 'fosi-dap-neo', preset: 'neo',
      codecs: {
        dsd: 'Uncompressed DSF/DFF. DSD64 can use DoP64 through the 3.5 mm output when audio processing is bypassed.',
        'usb-dac': 'UAC2 accepts stereo PCM up to 192 kHz at 32 bits and DoP64. UAC1 accepts 16- or 24-bit PCM at 44.1 or 48 kHz. Output is through the 3.5 mm jack.',
        bluetooth: 'Unavailable in Gnarlyr. Fosi firmware supports SBC output.',
        'bluetooth-in': 'Bluetooth is disabled on the DAP Neo in Gnarlyr.',
      },
      specs: {
        ...alphaSpecs,
        views: ['320 × 240 · wheel navigation · custom themes', 'Choose Cover, Cover (Full), Cassette, VU or Spectrum. Turn the wheel to browse and press Center to select.', 'docs.html#playing-styles', 'DAP Neo player views'],
        eq: ['10-band EQ · 10-filter PEQ · hardware EQ · stereo width', 'Import AutoEQ or Equalizer APO curves and save eight presets. The CS43198 can apply compatible curves of up to three filters. Other curves use software EQ during local playback.', 'docs.html#sound', 'DAP Neo sound settings'],
        price: [priceOf('fosi') || 'DAP Neo', 'Ships with Fosi firmware. Gnarlyr is a separate download.', 'install.html#fosi-neo', 'Check compatibility'],
        install: ['USB copy and reboot', 'Use DP3_V898.IMG on Fosi firmware and GNRNEO.IMG to update Gnarlyr.', 'install.html#fosi-neo', 'DAP Neo install guide'],
        restore: ['Stock DP3_V162.IMG copy', 'Copy the verified stock image to internal storage on a working DAP Neo. Contact Fosi Audio support if the internal drive is unavailable.', 'recovery.html#fosi-neo', 'DAP Neo recovery guide', 2],
        battery: ['Time left · 80% charge target · USB-powered listening', 'Battery care targets 80%. Choose Charge to 100% this time for a full charge, or Run from USB power to listen without regular charging.', 'docs.html#power', 'DAP Neo power settings'],
        'usb-dac': ['UAC2 up to 192 kHz/32-bit PCM · DoP64 · UAC1 fallback · hardware EQ', 'Uses the single CS43198 DAC and 3.5 mm single-ended output with UAC2 stereo PCM up to 192 kHz at 32 bits, stereo DoP64, UAC1 fallback, and compatible ≤3-filter hardware EQ up to 176.4 kHz. Tap Center to send play/pause, hold Center for the DAC menu, and use the wheel or Vol± for volume.', 'docs.html#usb-dac-audio', 'DAP Neo USB audio guide', 4],
        headphones: ['4 profiles · crossfeed · single-ended gain · 5 DAC filters · safe start volume', 'The single CS43198 DAC serves the 3.5 mm headphone output.', 'hardware.html#fosi-neo-hardware', 'DAP Neo audio hardware', 4],
        controls: ['Rotary wheel + Center · Vol± skip while locked · inline remotes · jumps & preview seek', 'Use the front rotary wheel and Center, side volume keys, and Power. The body has no dedicated Menu or Back buttons.', 'docs.html', 'DAP Neo player guide', 4],
        bluetooth: ['Bluetooth disabled in Gnarlyr', 'The DAP Neo supports SBC output with stock firmware. Gnarlyr disables the radio because the ECHO pin routing overlaps the Neo’s Center button.', 'hardware.html#fosi-neo-hardware', 'DAP Neo hardware', 0],
        jacks: ['3.5 mm single-ended only', 'The single CS43198 DAC feeds the 3.5 mm headphone jack.', 'hardware.html#fosi-neo-hardware', 'DAP Neo audio hardware', 2],
      },
    },
  };
  // The static ECHO cells supply shared features and the no-script fallback.
  // Give each setup its own cells before indexing ratings, links and filters.
  const models = Object.keys(devices);
  const setup = id => 'gnarlyr-' + id;
  const setupIds = models.map(setup);
  const brand = table.querySelector('thead [data-player="gnarlyr"]').firstChild.textContent;
  const setupName = id => brand + ' · ' + (playerApi?.getProfile(id)?.shortName || devices[id].heading);

  function versionLabel(id) {
    const version = document.createElement('small');
    version.setAttribute('data-setup-version', id);
    return version;
  }

  function displayVersions() {
    for (const id of models) {
      const profile = playerApi?.getProfile(id);
      const release = globalThis.gnarlyrReleases?.get(profile?.defaultTarget || id);
      const track = profile?.releaseTrack === 'alpha' ? release?.prerelease : release?.stable;
      const version = track?.tag || (release?.upcoming?.targetVersion
        ? 'v' + release.upcoming.targetVersion + ' · upcoming' : release?.primary?.tag);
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
    feature.textContent = label;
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

  function configureCell(cell, id) {
    const profile = devices[id];
    const player = playerApi?.getProfile(id);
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
    else if (codec) cell.replaceChildren(cell.firstChild, codec);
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

  for (const matrix of [table, formats]) {
    for (const template of matrix.querySelectorAll('[data-player="gnarlyr"]')) {
      const cells = models.map(id => id === 'echo' ? template : template.cloneNode(true));
      template.after(...cells.slice(1));
      cells.forEach((cell, i) => configureCell(cell, models[i]));
    }
  }
  document.addEventListener('gnarlyr:releases-updated', displayVersions);
  groups.gnarlyr = setupIds;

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
    actions.append(pickerAction('comparison-builds', brand + ' on all players', setupIds),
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
