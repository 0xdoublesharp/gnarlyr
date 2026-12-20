    const docsMenu = document.querySelector('.docs-menu');
    if (docsMenu) {
      document.addEventListener('click', (event) => {
        if (docsMenu.open && !docsMenu.contains(event.target)) docsMenu.open = false;
      });
      docsMenu.addEventListener('focusout', (event) => {
        if (event.relatedTarget && !docsMenu.contains(event.relatedTarget)) docsMenu.open = false;
      });
      docsMenu.addEventListener('keydown', (event) => {
        if (event.key === 'Escape' && docsMenu.open) {
          docsMenu.open = false;
          docsMenu.querySelector('summary').focus();
        }
      });
    }

    function revealLinkedHelp(hash = location.hash) {
      let id;
      try { id = decodeURIComponent(hash.slice(1)); } catch { return; }
      const target = document.getElementById(id);
      if (target instanceof HTMLDetailsElement) target.open = true;
    }
    window.addEventListener('hashchange', () => revealLinkedHelp());
    document.addEventListener('click', (event) => {
      const link = event.target instanceof Element ? event.target.closest('a[href^="#"]') : null;
      if (link) revealLinkedHelp(link.hash);
    });

    function commandText(code) {
      const lines = code.querySelectorAll('.cmd, .cmd-ps');
      return lines.length ? Array.from(lines, (line) => line.textContent).join('\n') : code.textContent;
    }
    document.querySelectorAll('[data-copy]').forEach((button) => {
      let resetTimer;
      let pointerType = '';
      button.addEventListener('pointerdown', (event) => { pointerType = event.pointerType; });
      button.addEventListener('click', async (event) => {
        const pointer = event.detail > 0 ? event.pointerType || pointerType : '';
        pointerType = '';
        const touchInput = pointer
          ? pointer === 'touch' || pointer === 'pen'
          : event.detail > 0 && matchMedia('(hover: none) and (pointer: coarse)').matches;
        const code = document.getElementById(button.dataset.copy);
        const label = button.querySelector('span');
        const status = document.getElementById(button.dataset.copy + '-status');
        const action = button.dataset.copyLabel || button.getAttribute('aria-label');
        button.dataset.copyLabel = action;
        clearTimeout(resetTimer);
        let holdMs = 2500;
        button.disabled = true;
        button.setAttribute('aria-busy', 'true');
        try {
          await navigator.clipboard.writeText(commandText(code));
          label.textContent = 'Copied';
          button.setAttribute('aria-label', action.replace(/^Copy /, 'Copied ') + '. Copy again.');
          status.textContent = 'Copied ' + action.replace(/^Copy /, '') + '.';
        } catch {
          const range = document.createRange();
          range.selectNodeContents(code);
          const selection = window.getSelection();
          selection.removeAllRanges();
          selection.addRange(range);
          label.textContent = 'Selected';
          button.setAttribute('aria-label', action.replace(/^Copy /, 'Selected ') + '. Copy again.');
          const shortcut = /Mac|iPhone|iPad/.test(navigator.platform) ? '⌘C' : 'Ctrl+C';
          status.textContent = touchInput
            ? 'Touch and hold the selected command, then choose Copy.'
            : 'Press ' + shortcut + ' to copy the selected command.';
          holdMs = 8000;
        } finally {
          button.disabled = false;
          button.removeAttribute('aria-busy');
          resetTimer = setTimeout(() => {
            label.textContent = 'Copy';
            button.setAttribute('aria-label', action);
            status.textContent = '';
          }, holdMs);
        }
      });
    });

    /* Interactive screen & app preview decks */
    const deckActivators = new Map();
    document.querySelectorAll('[data-deck]').forEach((deck) => {
      const tabs = Array.from(deck.querySelectorAll('[role="tab"]')).filter((el) => el.closest('[data-deck]') === deck);
      const panels = Array.from(deck.querySelectorAll('[data-deck-panel]')).filter((el) => el.closest('[data-deck]') === deck);
      if (!tabs.length || !panels.length) return;
      const syncGroup = deck.dataset.deckSync || '';
      const activateLocal = (key, moveFocus) => {
        if (!tabs.some((tab) => tab.dataset.deckTab === key)) return;
        tabs.forEach((tab) => {
          const selected = tab.dataset.deckTab === key;
          tab.setAttribute('aria-selected', selected ? 'true' : 'false');
          tab.tabIndex = selected ? 0 : -1;
          if (selected && moveFocus) tab.focus();
        });
        panels.forEach((panel) => {
          const active = panel.dataset.deckPanel === key;
          panel.classList.toggle('is-active', active);
          panel.setAttribute('aria-hidden', active ? 'false' : 'true');
          panel.querySelectorAll('a, button').forEach((el) => {
            if (el.closest('[data-deck]') !== deck) return;
            if (active) el.removeAttribute('tabindex');
            else el.setAttribute('tabindex', '-1');
          });
        });
        const themeHost = deck.closest('.theme-strip');
        if (themeHost) themeHost.dataset.activeTheme = key;
      };
      if (syncGroup) {
        if (!deckActivators.has(syncGroup)) deckActivators.set(syncGroup, []);
        deckActivators.get(syncGroup).push(activateLocal);
      }
      const activate = (key, moveFocus) => {
        activateLocal(key, moveFocus);
        if (syncGroup) {
          deckActivators.get(syncGroup).forEach((fn) => {
            if (fn !== activateLocal) fn(key, false);
          });
        }
      };
      tabs.forEach((tab, index) => {
        tab.addEventListener('click', () => activate(tab.dataset.deckTab, false));
        tab.addEventListener('keydown', (event) => {
          let next = -1;
          if (event.key === 'ArrowRight') next = (index + 1) % tabs.length;
          else if (event.key === 'ArrowLeft') next = (index - 1 + tabs.length) % tabs.length;
          else if (event.key === 'Home') next = 0;
          else if (event.key === 'End') next = tabs.length - 1;
          if (next >= 0) {
            event.preventDefault();
            activate(tabs[next].dataset.deckTab, true);
          }
        });
      });
    });

    /* Progressive-enhancement lightbox for full-size screenshot links */
    if (typeof HTMLDialogElement === 'function') {
      let dialog;
      let dialogImg;
      let dialogCaption;
      let dialogLink;
      let lastTrigger;
      const ensureLightbox = () => {
        if (dialog) return;
        dialog = document.createElement('dialog');
        dialog.className = 'lightbox';
        dialog.innerHTML =
          '<div class="lightbox-bar">' +
            '<span class="lightbox-caption"></span>' +
            '<div class="lightbox-actions">' +
              '<a class="lightbox-open" target="_blank" rel="noopener">↗</a>' +
              '<button class="lightbox-close" type="button" aria-label="Close">×</button>' +
            '</div>' +
          '</div>' +
          '<div class="lightbox-body"><img alt=""></div>';
        dialogCaption = dialog.querySelector('.lightbox-caption');
        dialogLink = dialog.querySelector('.lightbox-open');
        dialogImg = dialog.querySelector('img');
        dialog.querySelector('.lightbox-close').addEventListener('click', () => dialog.close());
        dialog.addEventListener('click', (event) => {
          if (event.target === dialog) dialog.close();
        });
        dialog.addEventListener('close', () => {
          if (lastTrigger && typeof lastTrigger.focus === 'function') lastTrigger.focus();
        });
        document.body.appendChild(dialog);
      };
      document.addEventListener('click', (event) => {
        if (event.defaultPrevented || event.metaKey || event.ctrlKey || event.shiftKey || event.altKey || event.button !== 0) return;
        const link = event.target instanceof Element ? event.target.closest('a.screen-image, a.desktop-shot') : null;
        if (!link) return;
        const href = link.getAttribute('href') || '';
        if (!/\.(?:png|jpe?g|webp|avif|gif)(?:\?.*)?$/i.test(href)) return;
        const img = link.querySelector('img');
        if (!img) return;
        event.preventDefault();
        ensureLightbox();
        lastTrigger = link;
        dialogImg.src = link.href;
        dialogImg.alt = img.alt || '';
        dialogCaption.textContent = img.alt || '';
        dialogLink.href = link.href;
        dialogLink.setAttribute('aria-label', img.alt || 'Open image');
        dialog.showModal();
      });
    }

    const changelogBar = document.querySelector('[data-changelog-filters]');
    if (changelogBar) {
      const buttons = Array.from(changelogBar.querySelectorAll('[data-changelog-filter]'));
      const entries = Array.from(document.querySelectorAll('[data-changelog-kind]'));
      const tocItems = Array.from(document.querySelectorAll('[data-changelog-toc]'));
      const status = document.querySelector('[data-changelog-status]');
      const earlierBetas = document.getElementById('earlier-betas');
      const earlierLink = document.querySelector('a[href="#earlier-betas"]');
      const earlierEntries = earlierBetas ? [...earlierBetas.querySelectorAll('[data-changelog-kind]')] : [];
      const valid = new Set(buttons.map((button) => button.dataset.changelogFilter));
      let active;
      const kindAtHash = () => {
        if (!location.hash) return null;
        let id;
        try { id = decodeURIComponent(location.hash.slice(1)); } catch { return null; }
        return document.getElementById(id)?.closest('[data-changelog-kind]')?.dataset.changelogKind;
      };
      const applyFilter = (kind, clearHiddenHash = false) => {
        active = valid.has(kind) ? kind : 'all';
        let shown = 0;
        entries.forEach((entry) => {
          const visible = active === 'all' || entry.dataset.changelogKind === active;
          entry.hidden = !visible;
          if (visible) shown += 1;
        });
        tocItems.forEach((item) => {
          item.hidden = active !== 'all' && item.dataset.changelogToc !== active;
        });
        if (earlierBetas) earlierBetas.hidden = !earlierEntries.some(entry => !entry.hidden);
        if (earlierLink && earlierBetas) (earlierLink.closest('li') || earlierLink).hidden = earlierBetas.hidden;
        buttons.forEach((button) => {
          button.setAttribute('aria-pressed', button.dataset.changelogFilter === active ? 'true' : 'false');
        });
        if (status) {
          const label = active === 'firmware' ? 'firmware' : active === 'companion' ? 'Companion' : 'total';
          status.textContent = `${shown} ${label} releases`;
        }
        if (history.replaceState) {
          const url = new URL(location.href);
          if (active === 'all') url.searchParams.delete('product');
          else url.searchParams.set('product', active);
          const hashKind = clearHiddenHash && kindAtHash();
          if (hashKind && active !== 'all' && hashKind !== active) url.hash = '';
          if (url.href !== location.href) {
            try {
              history.replaceState(history.state, '', url);
            } catch { /* Non-HTTP preview URLs keep working without history updates. */ }
          }
        }
      };
      buttons.forEach((button) => {
        button.addEventListener('click', () => applyFilter(button.dataset.changelogFilter, true));
      });
      const revealHash = () => {
        const kind = kindAtHash();
        if (kind && active !== 'all' && kind !== active) applyFilter(kind);
      };
      const initial = new URLSearchParams(location.search).get('product') || 'all';
      const hashKind = kindAtHash();
      applyFilter(initial !== 'all' && hashKind ? hashKind : initial);
      window.addEventListener('hashchange', revealHash);
    }

    revealLinkedHelp();
