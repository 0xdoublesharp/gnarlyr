(() => {
  const [table, formats] = document.querySelectorAll('.comparison-table');
  const playerSelect = document.querySelector('#comparison-players');
  const formatSelect = document.querySelector('#format-players');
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
    scores: new Map([...row.querySelectorAll('[data-score]')].filter(cell => cell.dataset.score !== 'unknown').map(cell => [
      cell.dataset.player, Number(cell.dataset.score),
    ])),
  }));
  let selected = new Set(groups[defaultPreset]);

  const presetFor = players => {
    if (players.size === allPlayers.length) return 'all';
    const match = Object.entries(groups).find(([, members]) =>
      members.length === players.size && members.every(player => players.has(player)));
    return match ? match[0] : 'custom';
  };

  // Shared links keep the view in the query string: compare names a preset, show lists other
  // selections in table order, and weight names a priority. The default view has none of them.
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

  function writeAddress() {
    const url = new URL(location.href);
    const query = url.searchParams;
    const preset = presetFor(selected);
    for (const key of ['compare', 'show', 'weight']) query.delete(key);
    if (preset === 'custom') query.set('show', allPlayers.filter(player => selected.has(player)).join(','));
    else if (preset !== defaultPreset) query.set('compare', preset);
    if (prioritySelect.value !== defaultWeight) query.set('weight', prioritySelect.value);
    url.search = query.toString().replaceAll('%2C', ',');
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

    const shared = rows.filter(row => players.every(player => row.scores.has(player)));
    const weights = shared.map(row => row.group === prioritySelect.value ? 3 : 1);
    const possible = weights.reduce((total, weight) => total + 4 * weight, 0);
    const results = players.map(player => {
      const points = shared.reduce((total, row, i) => total + row.scores.get(player) * weights[i], 0);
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
    linkField.value = location.href;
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
  readAddress();
  const query = new URLSearchParams(location.search);
  let funnelApplied = false;
  if (!query.has('compare') && !query.has('show')) {
    const bodyPlayer = document.body?.dataset.defaultPlayer;
    const stored = (() => { try { return localStorage.getItem('gnarlyr.player'); } catch { return null; } })();
    const funnel = bodyPlayer || stored || null;
    if (funnel === 'echo' && groups.echo) { selected = new Set(groups.echo); funnelApplied = true; }
    else if (funnel === 'echo-mini' && groups.mini) { selected = new Set(groups.mini); funnelApplied = true; }
    else if ((funnel === 'fosi-neo' || funnel === 'fosi-dap-neo') && groups.neo) { selected = new Set(groups.neo); funnelApplied = true; }
  }
  render();
  if (funnelApplied) writeAddress();
  for (const controls of document.querySelectorAll('.comparison-controls')) controls.hidden = false;
  ranking.hidden = false;
})();
