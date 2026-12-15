(() => {
  for (const tour of document.querySelectorAll('.player-tour')) {
    const tabs = tour.querySelector('.tour-tabs');
    const atlas = tour.querySelector('.tour-atlas');
    const compare = tour.querySelector('.tour-compare');
    const stage = tour.querySelector('.tour-stage');
    const grid = atlas.querySelector('.tour-rows');
    const group = atlas.querySelector('select');
    const search = atlas.querySelector('input[type="search"]');
    const scale = atlas.querySelector('input[type="checkbox"]');
    const dialog = tour.querySelector('dialog');
    const glass = tour.querySelector('.tour-glass');
    const wheel = tour.querySelector('.tour-wheel');
    const setup = tour.querySelector('.tour-setup');
    const [prev, next] = tour.querySelectorAll('.tour-controls button');
    const models = [...tour.querySelectorAll('template[data-model]')].map(template => {
      const tab = document.createElement('button');
      tab.type = 'button';
      tab.textContent = template.dataset.name;
      tabs.append(tab);
      const screens = [...template.content.children];
      const frames = screens.filter(frame => frame.hasAttribute('data-stop'))
        .sort((a, b) => Number(a.dataset.stop) - Number(b.dataset.stop));
      const title = document.createElement('strong');
      title.textContent = template.dataset.name;
      const size = document.createElement('small');
      size.textContent = screens[0].width + ' × ' + screens[0].height;
      title.append(size);
      atlas.querySelector('.tour-columns').append(title);
      const model = { tab, size, screens, frames, id: template.dataset.model, index: 0 };
      tab.onclick = () => select(model);
      return model;
    });
    const maxPixels = Math.max(...models.flatMap(model => model.screens.map(frame => frame.width)));
    const groups = new Set(models[0].screens.map(frame => frame.dataset.group));
    for (const name of groups) group.add(new Option(name, name));
    const neo = models.find(model => model.id === 'fosi-neo');
    const upright = new Map(neo?.screens.filter(frame => frame.dataset.scene.endsWith('-portrait'))
      .map(frame => [frame.dataset.scene.slice(0, -'-portrait'.length), frame]));
    if (upright.size) group.add(new Option('Neo upright', 'upright'), 1);
    let labels, mixed;
    function comparisonRows() {
      const rows = [];
      for (const [i, frame] of models[0].screens.entries()) {
        const { scene, group: section } = frame.dataset;
        if (mixed && !upright.has(scene)) continue;
        const scenes = models.map(model => model.screens[i]);
        const title = [...new Set(scenes.map(s => s.alt))].join(' / ');
        if (mixed) scenes[models.indexOf(neo)] = upright.get(scene);
        const text = (title + ' ' + section + ' ' + scene.replaceAll('-', ' ')).toLowerCase();
        rows.push({ title, scenes, section, text });
      }
      return rows;
    }
    function enlarge(image, name) {
      const enlarged = image.cloneNode();
      enlarged.loading = 'eager';
      enlarged.width = image.width * 2;
      enlarged.removeAttribute('height');
      dialog.querySelector('strong').textContent = name + ' · ' + image.alt + ' · ' + image.width + ' × ' + image.height;
      dialog.querySelector('figure').replaceChildren(enlarged);
      dialog.showModal();
    }
    dialog.querySelector('button').onclick = () => dialog.close();
    dialog.onclick = event => { if (event.target === dialog) dialog.close(); };
    function buildRows() {
      labels = comparisonRows();
      const fragment = document.createDocumentFragment();
      for (const row of labels) {
        const section = document.createElement('section');
        section.className = 'tour-row';
        const heading = document.createElement('h3');
        heading.textContent = row.title;
        const hint = document.createElement('span');
        hint.textContent = row.section;
        heading.append(hint);
        section.append(heading);
        row.scenes.forEach((frame, index) => {
          const button = document.createElement('button');
          const name = models[index].tab.textContent;
          button.type = 'button';
          button.setAttribute('aria-label', 'Enlarge ' + frame.alt + ' on ' + name);
          button.onclick = () => enlarge(frame, name);
          const image = frame.cloneNode();
          image.style.setProperty('--scaled-width', (100 * frame.width / maxPixels) + '%');
          if (frame.height > frame.width) image.style.setProperty('--fit', (100 * frame.width / frame.height) + '%');
          button.append(image);
          section.append(button);
        });
        fragment.append(section);
        row.node = section;
      }
      grid.replaceChildren(fragment);
    }
    function filter() {
      if (mixed !== (group.value === 'upright')) {
        mixed = group.value === 'upright';
        buildRows();
      }
      const terms = search.value.trim().toLowerCase().split(/\s+/);
      let count = 0;
      for (const row of labels) {
        row.node.hidden = (!mixed && group.value && group.value !== row.section) ||
          !terms.every(term => row.text.includes(term));
        if (!row.node.hidden) count++;
      }
      atlas.scrollTop = 0;
      if (!disclosure && atlas.getBoundingClientRect().top < 0) atlas.scrollIntoView();
      atlas.querySelector('output').textContent = count ? count + ' of ' + labels.length : 'No screens found';
      const visible = labels.find(row => !row.node.hidden);
      for (const [index, model] of models.entries()) {
        const sample = visible?.scenes[index];
        model.size.textContent = sample ? sample.width + ' × ' + sample.height : '';
      }
    }
    group.onchange = search.oninput = filter;
    scale.onchange = () => atlas.classList.toggle('match-scale', scale.checked);
    compare.onclick = () => select(null);
    let current;
    function show(step) {
      const { frames } = current;
      current.index = (current.index + step + frames.length) % frames.length;
      const frame = frames[current.index];
      const image = frame.cloneNode();
      image.loading = disclosure && !disclosure.open ? 'lazy' : 'eager';
      glass.replaceChildren(image);
      tour.querySelector('.tour-info strong').textContent = frame.alt;
      stage.querySelector('output').textContent = (current.index + 1) + ' / ' + frames.length;
      wheel.style.setProperty('--turn', (current.index * 360 / frames.length) + 'deg');
    }
    function select(model) {
      current = model;
      for (const item of models) item.tab.setAttribute('aria-pressed', String(model === item));
      compare.setAttribute('aria-pressed', String(!model));
      stage.hidden = !model;
      atlas.hidden = !!model;
      if (!model) {
        if (!disclosure || disclosure.open) filter();
        return;
      }
      tour.dataset.model = model.id;
      tour.querySelector('.tour-name').textContent = model.tab.textContent;
      if (setup) {
        setup.href = '?player=' + model.id + '#' + model.id;
        setup.textContent = 'Check ' + model.tab.textContent + ' setup →';
      }
      wheel.hidden = model.id !== 'fosi-neo';
      tour.querySelector('.tour-info p').textContent = wheel.hidden
        ? 'Use the arrows to explore the screens.' : 'Turn the wheel or use the arrows to explore.';
      show(0);
    }
    prev.onclick = () => show(-1);
    next.onclick = () => show(1);
    tour.addEventListener('keydown', event => {
      if (!current || !['ArrowLeft', 'ArrowRight'].includes(event.key)) return;
      event.preventDefault();
      show(event.key === 'ArrowRight' ? 1 : -1);
    });
    function angle(event) {
      const rect = wheel.getBoundingClientRect();
      return Math.atan2(event.clientY - rect.top - rect.height / 2, event.clientX - rect.left - rect.width / 2);
    }
    let lastAngle, dragged, travel;
    wheel.onpointerdown = event => {
      wheel.setPointerCapture(event.pointerId);
      lastAngle = angle(event);
      dragged = false;
      travel = 0;
    };
    wheel.onpointermove = event => {
      if (!wheel.hasPointerCapture(event.pointerId)) return;
      const a = angle(event);
      const delta = a - lastAngle;
      lastAngle = a;
      travel += Math.atan2(Math.sin(delta), Math.cos(delta));
      const detent = 2 * Math.PI / current.frames.length;
      while (Math.abs(travel) >= detent) {
        dragged = true;
        const direction = Math.sign(travel);
        travel -= direction * detent;
        show(direction);
      }
    };
    wheel.onclick = event => { if (!dragged || !event.detail) show(1); };
    const disclosure = tour.closest('details');
    if (disclosure) {
      const openFromLink = () => {
        if (location.hash === '#' + disclosure.id) disclosure.open = true;
      };
      disclosure.addEventListener('toggle', () => {
        if (disclosure.open && !current) filter();
      });
      openFromLink();
      window.addEventListener('hashchange', openFromLink);
    }
    const requested = new URLSearchParams(location.search).get('player');
    select(models.find(item => item.id === requested) || null);
  }
})();
