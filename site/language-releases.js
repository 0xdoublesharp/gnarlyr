(() => {
  "use strict";
  const builtIn = /^(en|de|es|fr|ja|pt|zh|qps)$/i;
  const revisionTag = /^languages-(v[0-9a-zA-Z.-]+)-r([1-9]\d{0,7})$/;

  function packsFor(tag, releases, base) {
    const packs = new Map();
    const sources = [];
    for (const item of releases) {
      if (!item || item.draft || !Array.isArray(item.assets)) continue;
      const update = revisionTag.exec(item.tag_name);
      const revision = item.tag_name === tag ? 1 : update?.[1] === tag ? Number(update[2]) : 0;
      if (!revision || (update && revision < 2)) continue;
      if (item.html_url !== base + "/tag/" + item.tag_name) continue;
      sources.push({ item, revision });
    }
    for (const { item, revision } of sources.sort((a, b) => a.revision - b.revision)) {
      for (const asset of item.assets) {
        const code = /^([A-Za-z0-9-]{1,5})\.pack$/.exec(asset?.name)?.[1];
        if (!code || builtIn.test(code) || asset.size > 65535) continue;
        const url = base + "/download/" + item.tag_name + "/" + asset.name;
        if (asset.browser_download_url !== url) continue;
        const sha = /^sha256:([0-9a-f]{64})$/i.exec(asset.digest)?.[1];
        if (revision > 1 && !sha) continue;
        const key = code.toLowerCase();
        const prior = packs.get(key);
        if (prior && (prior.code !== code || prior.revision >= revision)) continue;
        packs.set(key, { url, code, revision, sha, source: item.html_url });
      }
    }
    return packs;
  }

  function feedback(base, tag, code, revision) {
    const label = [tag, code, revision ? "r" + revision : ""].filter(Boolean).join(" · ");
    const issue = new URL(base.replace(/\/releases$/, "") + "/issues/new");
    issue.search = new URLSearchParams({
      template: "site-issue.yml",
      area: "Language Pack Builder",
      title: "Translation · " + label,
      details: "Player language pack · " + label +
        "\nPlayer model and menu or screen\n\nCurrent wording\n\nSuggested wording\n\nReason for the change\n",
    });
    return issue.href;
  }

  globalThis.LanguageReleases = Object.freeze({ packsFor, feedback });
  const api = globalThis.gnarlyrReleases;
  if (!api) return;
  const byId = id => document.getElementById(id);
  const firmware = byId("language-firmware");
  const language = byId("pack-language");
  const help = byId("language-firmware-help");
  const cards = [...document.querySelectorAll("#download-packs .download-card")];
  const tools = document.querySelector(".language-tools");
  const base = api.config.releasesUrl;
  const echo = api.config.targets.echo;
  const stable = echo.releases.stable;
  const preview = echo.releases.prerelease;
  const local = stable?.previewOnly || preview?.previewOnly;
  const names = new Map();
  for (const [index, card] of cards.entries()) {
    for (const link of card.querySelectorAll(".language-pack-grid a")) {
      const code = link.getAttribute("href").split("/").pop().split(".")[0];
      names.set(code, { label: link.textContent.replace(/ ↓$/, ""), index });
    }
  }
  const currentPlayer = globalThis.gnarlyrPlayer?.get?.();
  const requested = new URLSearchParams(location.search).get("firmware");
  let chosen = "";
  let feed = [];

  // Every 1.0.x build was ECHO-only and shares one template. Later builds use the current one.
  function templateFor(tag) {
    const version = api.parseVersionTag(tag);
    if (!version) return "unavailable";
    return version.majorRaw === "1" && version.minorRaw === "0" ? "stable" : "preview";
  }

  function show() {
    const tag = firmware.value;
    tools.dataset.firmware = tag;
    const option = firmware.selectedOptions[0];
    const disabled = option.dataset.pending === "true";
    const template = option.dataset.template;
    const release = feed.find(item => item.tag_name === tag);
    const available = disabled ? new Map() : packsFor(tag, feed, base);
    if (!release && (template === "stable" || tag === stable.tag || (local && disabled))) {
      for (const code of names.keys()) {
        const url = base + "/download/" + tag + "/" + code + ".pack";
        available.set(code.toLowerCase(), { code, url, revision: 1 });
      }
    }
    const packs = [...available.values()].map(pack => {
      const known = names.get(pack.code);
      let label = known?.label;
      if (!label) {
        try {
          const native = new Intl.DisplayNames(pack.code, {type:"language"}).of(pack.code);
          label = native + " (" + pack.code + ")";
        } catch { label = pack.code; }
      }
      return { ...pack, label, index: known?.index ?? 2 };
    }).sort((a, b) => a.label.localeCompare(b.label));
    const selected = language.value;
    language.replaceChildren(new Option("All languages", ""), ...packs.map(p => new Option(p.label, p.code)));
    const pick = packs.find(pack => pack.code === selected);
    language.value = pick?.code ?? "";
    byId("pack-filter").hidden = !packs.length;
    for (const [index, card] of cards.entries()) {
      const links = packs.filter(pack => pack.index === index && (!pick || pick === pack));
      card.hidden = !links.length;
      const grid = card.querySelector(".language-pack-grid");
      grid.replaceChildren();
      for (const pack of links) {
        const link = document.createElement("a");
        link.className = "button language-secondary";
        if (disabled) link.setAttribute("aria-disabled", "true");
        else link.href = pack.url;
        link.textContent = pack.label + " · r" + pack.revision + " ↓";
        link.dir = "auto";
        grid.append(link);
        if (pack.revision > 1) {
          const note = document.createElement("a");
          note.href = pack.source;
          note.className = "text-link";
          note.textContent = pack.code + " · revision " + pack.revision + " notes ↗";
          grid.append(note);
          const details = document.createElement("details");
          const summary = document.createElement("summary");
          const digest = document.createElement("code");
          summary.textContent = pack.code + " · SHA-256";
          digest.textContent = pack.sha;
          details.append(summary, digest);
          grid.append(details);
        }
      }
    }
    help.textContent = disabled ? tag + " packs will be available when this firmware is published." :
      !packs.length ? "No downloadable packs for " + tag + "." :
      "Copy the pack to internal storage in /.gnarlyr/lang/. The revision number tracks translation changes.";
    const releaseLink = byId("pack-release");
    releaseLink.hidden = disabled;
    releaseLink.textContent = "Firmware " + tag + " ↗";
    const sums = byId("pack-checksums");
    sums.hidden = disabled || pick?.revision > 1 || (release && !release.assets.some(a => a.name === "SHA256SUMS"));
    if (disabled) {
      releaseLink.removeAttribute("href");
      sums.removeAttribute("href");
    } else {
      releaseLink.href = base + "/tag/" + tag;
      sums.href = base + "/download/" + tag + "/SHA256SUMS";
      sums.textContent = tag + " · original checksums ↓";
    }
    byId("pack-feedback").href = feedback(base, tag, pick?.code, pick?.revision);
    tools.hidden = template === "unavailable";
    byId("pack-template").textContent = tag + " · Change firmware ↑";
    if (tools.hidden) help.textContent += " This version needs a different builder template.";
  }

  function refresh() {
    feed = local ? [] : api.assets().filter(item => item && !item.draft && Array.isArray(item.assets));
    const tags = new Set(["v1.0.0", "v1.0.1", stable.tag]);
    for (const item of feed) {
      const tag = item.tag_name;
      if (!api.parseVersionTag(tag) || api.compareSemver(tag, "v1.0.0") < 0 ||
          item.html_url !== base + "/tag/" + tag) continue;
      if (Object.keys(api.config.targets).some(id => api.matchTargetAssets(id, item.assets))) tags.add(tag);
    }
    const upcoming = preview?.tag ?? (echo.upcoming && "v" + echo.upcoming.targetVersion);
    if (upcoming && (preview || ![...tags].some(tag => api.compareSemver(tag, upcoming) >= 0))) tags.add(upcoming);
    const sorted = [...tags].sort((a,b) => api.compareSemver(b,a));
    const later = currentPlayer && currentPlayer !== "echo" ?
      sorted.filter(tag => templateFor(tag) === "preview") : sorted;
    const target = later.find(tag => api.parseVersionTag(tag)?.channel === "stable") ?? later[0];
    const preferred = chosen || requested || target || stable.tag;
    firmware.replaceChildren(...sorted.map(tag => {
      const pending = (tag === stable.tag && stable.previewOnly) ||
        (tag === upcoming && (preview?.previewOnly || !feed.some(item => item.tag_name === tag) && !preview));
      const label = api.formatReleaseLabel?.({tag, channel: api.parseVersionTag(tag)?.channel}) || tag;
      const name = tag === upcoming && pending ? echo.upcoming?.label || "Early Preview" :
        [label, templateFor(tag) === "stable" && "ECHO", pending && "Local preview"].filter(Boolean).join(" · ");
      const option = new Option(name,tag);
      option.dataset.pending = String(Boolean(pending));
      option.dataset.template = templateFor(tag);
      return option;
    }));
    const oldTemplate = tools.dataset.firmware;
    firmware.value = tags.has(preferred) ? preferred : stable.tag;
    if (oldTemplate && oldTemplate !== firmware.value) {
      firmware.dispatchEvent(new Event("change"));
    } else show();
  }

  firmware.addEventListener("change", () => { chosen = firmware.value; show(); });
  language.addEventListener("change", () => { chosen = firmware.value; show(); });
  tools.addEventListener("focusin", () => { chosen = firmware.value; });
  document.addEventListener("gnarlyr:releases-updated", refresh);
  refresh();
})();
