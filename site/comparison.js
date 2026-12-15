(() => {
  const [table, formats] = document.querySelectorAll('.comparison-table');
  const playerSelect = document.querySelector('#comparison-players');
  const formatSelect = document.querySelector('#format-players');
  const deviceSelect = document.querySelector('#comparison-gnarlyr-player');
  const playerApi = globalThis.gnarlyrPlayer;
  const playerName = document.querySelector('[data-gnarlyr-player-name]');
  const headings = [table, formats].map(matrix => matrix.querySelector('thead [data-player="gnarlyr"] small'));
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
  const names = new Map([...table.querySelectorAll('thead [data-player]')].map(heading => [
    heading.dataset.player, heading.firstChild.textContent,
  ]));
  const allPlayers = [...names.keys()];
  const rows = [...table.querySelectorAll('tbody tr')].filter(row => row.querySelector('[data-score]')).map(row => ({
    group: row.parentElement.dataset.group,
    cells: new Map([...row.querySelectorAll('[data-score]')].map(cell => [cell.dataset.player, cell])),
  }));
  let selected = new Set(groups[defaultPreset]);
  const devices = {
    echo: { heading: 'ECHO', slug: 'echo', preset: 'echo' },
    'echo-mini': {
      heading: 'ECHO MINI', slug: 'echo-mini', preset: 'mini',
      codecs: {
        dsd: 'Uncompressed DSF/DFF. DSD64 plays as 88.2 kHz PCM on the dual CS43131 DACs.',
        'usb-dac': 'UAC2 accepts stereo PCM up to 192 kHz at 32 bits. UAC1 accepts 16- or 24-bit PCM at 44.1 or 48 kHz.',
      },
      specs: {
        price: ['512 MB only · check storage', 'The 8 GB listing is a different model. No 512 MB offer has been verified.', 'install.html#echo-mini-512', 'Check your MINI'],
        formats: ['FLAC, MP3, WAV, AIFF, AAC-LC, ALAC, Vorbis, Opus, APE, WMA Standard, and DSF/DFF', 'Uncompressed DSD64 plays as 88.2 kHz PCM on the ECHO MINI.', 'docs.html#music', 'Player guide', 3],
        install: ['USB copy (512 MB)', 'On the 512 MB model, use MINIV898.IMG for a first install from FiiO firmware and GNRM512.IMG to update Gnarlyr. The 8 GB model is emulator-only and should keep stock firmware.', 'install.html#echo-mini-512', 'ECHO MINI install guide'],
        restore: ['Stock reinstall · FiiO support', 'Use FiiO’s stock firmware for your storage variant. Contact FiiO support if the player will not start.', 'recovery.html#choose-player', 'ECHO MINI recovery guide', 3],
        battery: ['Time left · charge and play', 'Check the estimated time left and choose Charge & play to listen while the ECHO MINI charges over USB.', 'docs.html#power', 'ECHO MINI power settings'],
        'usb-dac': ['UAC2 up to 192 kHz/32-bit PCM · UAC1 fallback', 'USB DAC mode uses software EQ for stereo PCM. UAC1 supports 16- or 24-bit PCM at 44.1 or 48 kHz.', 'docs.html#usb-dac-audio', 'ECHO MINI USB audio guide', '3'],
        headphones: ['4 profiles · crossfeed · 3 gain levels · 5 DAC filters · safe start volume', 'Dual CS43131 DACs serve the single-ended and balanced headphone jacks.', 'hardware.html#compatibility', 'ECHO MINI audio hardware', 4],
        controls: ['8 tap/hold mappings · skip while locked · jumps & preview seek', 'The five front buttons and Power key provide playback shortcuts and configurable tap and hold actions.', 'docs.html', 'ECHO MINI player guide', 4],
        jacks: ['3.5 mm single-ended · 4.4 mm balanced', 'The ECHO MINI has both wired headphone outputs.', 'hardware.html#compatibility', 'ECHO MINI audio hardware', 4],
      },
    },
    'fosi-neo': {
      heading: 'DAP Neo', slug: 'fosi-dap-neo', preset: 'neo',
      codecs: {
        dsd: 'Uncompressed DSF/DFF. DSD64 can use DoP64 through the 3.5 mm output when audio processing is bypassed.',
        'usb-dac': 'USB DAC mode uses the single CS43198 DAC and the 3.5 mm single-ended output.',
        bluetooth: 'Hardware SBC · firmware pending',
      },
      specs: {
        price: ['$79.99 · updates only', 'Sold with Fosi firmware and a 16 GB card. First installation of Gnarlyr from stock firmware is unavailable.', 'install.html#fosi-neo', 'Check compatibility'],
        install: ['Preview update · USB copy', 'Use GNRNEO.IMG to update an existing Gnarlyr preview. A first install from stock firmware is unverified.', 'install.html#fosi-neo', 'DAP Neo install guide'],
        restore: ['Stock DP3_V162.IMG copy', 'Copy the verified stock image to internal storage on a working DAP Neo. Contact Fosi Audio support if the internal drive is unavailable.', 'recovery.html#fosi-neo', 'DAP Neo recovery guide', 2],
        battery: ['Time left · 80% charge target · USB-powered listening', 'Battery care targets 80%. Choose Charge to 100% this time for a full charge, or Run from USB power to listen without regular charging.', 'docs.html#power', 'DAP Neo power settings'],
        'usb-dac': ['UAC2 up to 192 kHz/32-bit PCM · DoP64 · UAC1 fallback · hardware EQ', 'Uses the single CS43198 DAC and 3.5 mm single-ended output with UAC2 stereo PCM up to 192 kHz at 32 bits, stereo DoP64, UAC1 fallback, and compatible ≤3-filter hardware EQ up to 176.4 kHz. Tap Center to send play/pause, hold Center for the DAC menu, and use the wheel or Vol± for volume.', 'docs.html#usb-dac-audio', 'DAP Neo USB audio guide', 4],
        headphones: ['4 profiles · crossfeed · single-ended gain · 5 DAC filters · safe start volume', 'The single CS43198 DAC serves the 3.5 mm headphone output.', 'hardware.html#fosi-neo-hardware', 'DAP Neo audio hardware', 4],
        controls: ['Rotary wheel + Center · Vol± skip while locked · inline remotes · jumps & preview seek', 'Use the front rotary wheel and Center, side volume keys, and Power. The body has no dedicated Menu or Back buttons.', 'docs.html', 'DAP Neo player guide', 4],
        bluetooth: ['Hardware SBC · firmware pending', 'The DAP Neo has SBC Bluetooth hardware. Gnarlyr has yet to enable its Bluetooth pin routing.', 'hardware.html#fosi-neo-hardware', 'DAP Neo hardware', 'unknown'],
        jacks: ['3.5 mm single-ended only', 'The single CS43198 DAC feeds the 3.5 mm headphone jack.', 'hardware.html#fosi-neo-hardware', 'DAP Neo audio hardware', 2],
      },
    },
  };
  const deviceCells = [...table.querySelectorAll('[data-gnarlyr-spec]')].map(cell => ({
    cell,
    original: [...cell.childNodes],
    details: cell.querySelector('details'),
    score: cell.dataset.score,
  }));
  const codecCells = [...formats.querySelectorAll('[data-gnarlyr-format]')].map(cell => ({
    cell,
    original: [...cell.childNodes],
  }));
  const retailer = table.querySelector('[data-gnarlyr-spec="price"] .comparison-price-link');
  const deviceForPreset = preset => Object.keys(devices).find(id => devices[id].preset === preset);
  let device = 'echo';

  function selectDevice(value) {
    const normalized = playerApi?.normalize?.(value) || value;
    return Object.hasOwn(devices, normalized) ? normalized
      : Object.keys(devices).find(id => (playerApi?.getProfile?.(id)?.slug || devices[id].slug) === value);
  }

  function renderDevice() {
    const profile = devices[device];
    const player = playerApi?.getProfile?.(device);
    const displayName = player?.name || [...deviceSelect.options].find(option => option.value === device)?.textContent;
    playerName.textContent = displayName || profile.heading;
    deviceSelect.value = device;
    for (const heading of headings) heading.textContent = player?.shortName || profile.heading;
    for (const { cell, original, details, score } of deviceCells) {
      const spec = profile.specs?.[cell.getAttribute('data-gnarlyr-spec')];
      if (!spec) {
        cell.replaceChildren(...original);
        if (score !== undefined) cell.dataset.score = score;
        continue;
      }
      const [label, description, path, source, points] = spec;
      const content = document.createElement('details');
      content.open = cell.querySelector('details').open;
      const summary = document.createElement('summary');
      if (points !== undefined) {
        cell.dataset.score = String(points);
        const badge = document.createElement('span');
        badge.className = 'comparison-score';
        const unknown = points === 'unknown';
        badge.setAttribute('aria-label', unknown ? 'Support not established' : `${points} out of 4`);
        badge.textContent = unknown ? '?' : String(points);
        summary.append(badge);
      }
      const feature = document.createElement('span');
      feature.textContent = label;
      summary.append(feature);
      const copy = document.createElement('p');
      copy.textContent = description;
      content.append(summary, copy);
      if (path) {
        const sources = document.createElement('p');
        sources.className = 'comparison-sources';
        const link = document.createElement('a');
        const http = /^https?:$/i.test(location.protocol || '');
        link.setAttribute('href', http ? `/${player?.slug || profile.slug}/${path}` : path);
        link.textContent = source;
        sources.append(link);
        content.append(sources);
      }
      cell.replaceChildren(...original.map(node => node === details ? content : node));
    }
    for (const { cell, original } of codecCells) {
      const copy = profile.codecs?.[cell.getAttribute('data-gnarlyr-format')];
      if (copy) cell.replaceChildren(original[0], copy);
      else cell.replaceChildren(...original);
    }
    if (retailer) {
      // A hardware offer for another storage variant never belongs in this column.
      const offer = player?.shop;
      retailer.hidden = !offer || offer.target !== player.defaultTarget;
      if (retailer.hidden) delete retailer.dataset.shopFor;
      else retailer.dataset.shopFor = offer.target;
      retailer.setAttribute('href', retailer.hidden ? '#hardware-prices' : offer.url);
      retailer.setAttribute('aria-label', `Buy on Amazon (${displayName})`);
    }
  }

  const presetFor = players => {
    if (players.size === allPlayers.length) return 'all';
    const match = Object.entries(groups).find(([, members]) =>
      members.length === players.size && members.every(player => players.has(player)));
    return match ? match[0] : 'custom';
  };

  // Shared links keep the view in the query string: compare names a preset, show lists other
  // selections in table order, and weight names a priority. Include even the
  // default model and preset so the recipient's saved player can't change the result.
  function readAddress() {
    const query = new URLSearchParams(location.search);
    const shown = new Set((query.get('show') ?? '').split(/[\s,]+/).filter(player => names.has(player)));
    const preset = query.get('compare');
    if (shown.size >= minimumPlayers) selected = shown;
    else if (preset === 'all') selected = new Set(allPlayers);
    else if (Object.hasOwn(groups, preset)) selected = new Set(groups[preset]);
    const weight = query.get('weight');
    prioritySelect.value = weights.includes(weight) ? weight : defaultWeight;
  }

  function viewAddress() {
    const url = new URL(location.href);
    const query = url.searchParams;
    const preset = presetFor(selected);
    if (routed !== device) query.set('player', device);
    else query.delete('player');
    for (const key of ['compare', 'show', 'weight']) query.delete(key);
    if (preset === 'custom') query.set('show', allPlayers.filter(player => selected.has(player)).join(','));
    else query.set('compare', preset);
    if (prioritySelect.value !== defaultWeight) query.set('weight', prioritySelect.value);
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
  for (const [index, controls] of [...document.querySelectorAll('.comparison-controls')].entries()) {
    const select = controls.querySelector('select[id$="-players"]');
    if (!select) continue;
    const custom = new Option('Custom selection', 'custom');
    custom.disabled = custom.hidden = true;
    select.add(custom);
    const picker = document.createElement('fieldset');
    picker.className = 'comparison-picker';
    const legend = document.createElement('legend');
    legend.textContent = 'Show';
    picker.append(legend);
    for (const player of allPlayers) {
      const label = document.createElement('label');
      const input = document.createElement('input');
      input.type = 'checkbox';
      input.value = player;
      input.id = `players-${index}-${player}`;
      label.htmlFor = input.id;
      if (player === 'gnarlyr') label.classList.add('comparison-highlight');
      label.append(input, names.get(player));
      picker.append(label);
      checkboxes.push(input);
    }
    controls.append(picker);
  }

  function render() {
    const players = allPlayers.filter(player => selected.has(player));
    const wide = players.length > 8;
    playerSelect.value = formatSelect.value = presetFor(selected);
    for (const input of checkboxes) {
      input.checked = selected.has(input.value);
      input.disabled = input.checked && players.length <= minimumPlayers;
    }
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
      const bar = document.createElement('progress');
      bar.max = 100;
      bar.value = score;
      bar.setAttribute('aria-hidden', 'true');
      const value = document.createElement('strong');
      value.textContent = `${score}/100`;
      entry.append(name, bar, value);
      if (player === 'gnarlyr') entry.classList.add('comparison-highlight');
      return entry;
    }));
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
      selected = new Set(groups[select.value] ?? allPlayers);
      update();
    });
  }
  for (const input of checkboxes) {
    input.addEventListener('change', () => {
      if (input.checked) selected.add(input.value);
      else if (selected.size > minimumPlayers) selected.delete(input.value);
      update();
    });
  }
  prioritySelect.addEventListener('change', update);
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
  if (funnelPreset) selected = new Set(groups[devices[device].preset]);
  renderDevice();
  render();
  if (funnelPreset && !routed) writeAddress();

  function onDeviceChange(value) {
    const next = selectDevice(value);
    if (!next || device === next) return;
    device = next;
    selected = new Set(groups[devices[next].preset]);
    renderDevice();
    update();
  }

  function changeDevice(model) {
    if (playerApi) playerApi.set(model, { navigate: true });
    else onDeviceChange(model);
  }
  deviceSelect.addEventListener('change', () => changeDevice(deviceSelect.value));
  document.addEventListener('gnarlyr:playerchange', event => onDeviceChange(event.detail.player));
  for (const controls of document.querySelectorAll('.comparison-controls')) controls.hidden = false;
  ranking.hidden = false;
})();
