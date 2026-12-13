(() => {
  for (const tour of document.querySelectorAll('.player-tour')) {
    const tabs = tour.querySelector('.tour-tabs');
    const glass = tour.querySelector('.tour-glass');
    const wheel = tour.querySelector('.tour-wheel');
    const [prev, next] = tour.querySelectorAll('.tour-controls button');
    const models = [...tour.querySelectorAll('template[data-model]')].map(template => {
      const tab = document.createElement('button');
      tab.type = 'button';
      tab.textContent = template.dataset.name;
      tabs.append(tab);
      const model = { tab, id: template.dataset.model, frames: template.content.children, index: 0 };
      tab.onclick = () => select(model);
      return model;
    });
    let current;
    function show(step) {
      const { frames } = current;
      current.index = (current.index + step + frames.length) % frames.length;
      const frame = frames[current.index];
      const image = frame.cloneNode();
      image.loading = 'lazy';
      glass.replaceChildren(image);
      tour.querySelector('.tour-info strong').textContent = frame.alt;
      tour.querySelector('output').textContent = (current.index + 1) + ' / ' + frames.length;
      wheel.style.setProperty('--turn', (current.index * 360 / frames.length) + 'deg');
    }
    function select(model) {
      current = model;
      for (const item of models) item.tab.setAttribute('aria-pressed', String(model === item));
      tour.dataset.model = model.id;
      tour.querySelector('.tour-name').textContent = model.tab.textContent;
      wheel.hidden = model.id !== 'fosi-neo';
      tour.querySelector('.tour-info p').textContent = wheel.hidden
        ? 'Use the arrows to explore the screens.' : 'Turn the wheel or use the arrows to explore.';
      show(0);
    }
    prev.onclick = () => show(-1);
    next.onclick = () => show(1);
    tour.addEventListener('keydown', event => {
      if (!['ArrowLeft', 'ArrowRight'].includes(event.key)) return;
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
      openFromLink();
      window.addEventListener('hashchange', openFromLink);
    }
    const requested = new URLSearchParams(location.search).get('player') ||
      document.documentElement.dataset.selectedPlayer || document.body.dataset.defaultPlayer;
    select(models.find(item => item.id === requested) || models[0]);
  }
})();
