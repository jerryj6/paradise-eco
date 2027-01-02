/**
 * Paradise Eco · Studio Controller
 *
 * Bridges the Studio to either:
 *   1. Native Tauri v2 Rust backend (`paradise-core`, native serialport UART)
 *   2. Pure browser engine (`ParadiseEcoEngine` + Web Serial `ParadiseEcoFlash`)
 */
(function () {
  'use strict';

  const isTauri = Boolean(window.__TAURI_INTERNALS__ && window.__TAURI_INTERNALS__.invoke);
  const tauriInvoke = (cmd, args) => window.__TAURI_INTERNALS__.invoke(cmd, args);
  const ALL_LANGS = ['JP', 'EN', 'FR', 'DE', 'PT', 'ES', 'IT', 'ZH', 'KO'];

  const maxButton = document.getElementById('btn-max-mods');
  const maxFlags = ['qolWakeFix', 'qolAutoSitter', 'qolDayPass', 'qolWakeShift',
    'qolNoPenalty', 'qolAlertVolume', 'qolTelemetryHud', 'qolTravelFreeze'];
  const state = {
    romBytes: null,
    romName: '',
    romUnitFingerprint: null,
    inspection: null,
    builtArtifact: null,
    preflightPlan: null,
    selectedSerialPort: null,
    liveBackups: new Map(), // unit_fingerprint -> { bytes, sha256, filename, edition_name, unit_fingerprint, recoveryLocation }
    profile: 'space_compactor',
    powerCore: false,
    fineUiEco: false,
    compactArc2: false,
    wave3Lz4All: false,
    deflateSprites: false,
    lossyPreset: 'off',
    pruneFonts: false,
    keepLangs: new Set(ALL_LANGS),
    qolWakeFix: false,
    qolAutoSitter: false,
    qolDayPass: false,
    qolWakeShift: false,
    qolNoPenalty: false,
    qolAlertVolume: false,
    qolTelemetryHud: false,
    qolTravelFreeze: false,
    appTotp: false,
    appPico8: false,
    p8Carts: [],      // [{ name, title, rawBytes, compiledLen, gfx, funcCount, codeLen }]
    spaceAnalyzer: null,
    analyzerToken: 0,
    uartBusy: false, building: false, neonLayout: false,
  };

  /* ---- DOM References ---- */
  const el = {
    dropzone: document.getElementById('dropzone'),
    fileInput: document.getElementById('rom-file-input'),
    romName: document.getElementById('rom-name'),
    romMeta: document.getElementById('rom-meta'),
    waveTag: document.getElementById('wave-tag'),
    runtimeBadge: document.getElementById('runtime-badge-text'),
    optPower: document.getElementById('opt-power-core'),
    optFineUi: document.getElementById('opt-fine-ui'),
    optCompact: document.getElementById('opt-compact-arc2'),
    optWave3Lz4: document.getElementById('opt-wave3-lz4'),
    rowWave3Lz4: document.getElementById('row-wave3-lz4'),
    optDeflateSprites: document.getElementById('opt-deflate-sprites'),
    rowDeflateSprites: document.getElementById('row-deflate-sprites'),
    valDeflateEst: document.getElementById('val-deflate-est'),
    rowLossyPreset: document.getElementById('row-lossy-preset'),
    lossySeg: document.getElementById('lossy-seg'),
    valLossyEst: document.getElementById('val-lossy-est'),
    optPruneFonts: document.getElementById('opt-prune-fonts'),
    qolCard: document.getElementById('qol-card'),
    qolMylabNote: document.getElementById('qol-mylab-note'),
    btnQolBalanced: document.getElementById('btn-qol-balanced'),
    btnQolOff: document.getElementById('btn-qol-off'),
    optQolWakeFix: document.getElementById('opt-qol-wake-fix'),
    optQolAutoSitter: document.getElementById('opt-qol-auto-sitter'),
    optQolDayPass: document.getElementById('opt-qol-day-pass'),
    optQolWakeShift: document.getElementById('opt-qol-wake-shift'),
    optQolNoPenalty: document.getElementById('opt-qol-no-penalty'),
    optQolAlertVolume: document.getElementById('opt-qol-alert-volume'),
    optQolTelemetryHud: document.getElementById('opt-qol-telemetry-hud'),
    optQolTravelFreeze: document.getElementById('opt-qol-travel-freeze'),
    programsCard: document.getElementById('programs-card'),
    programsMylabNote: document.getElementById('programs-mylab-note'),
    optAppTotp: document.getElementById('opt-app-totp'),
    optAppPico8: document.getElementById('opt-app-pico8'),
    pico8ConfigPanel: document.getElementById('pico8-config-panel'),
    p8Dropzone: document.getElementById('p8-dropzone'),
    p8FileInput: document.getElementById('p8-file-input'),
    p8BudgetLabel: document.getElementById('p8-budget-label'),
    p8BudgetBar: document.getElementById('p8-budget-bar'),
    p8Err: document.getElementById('p8-err'),
    p8CartList: document.getElementById('p8-cart-list'),
    valArc2Est: document.getElementById('val-arc2-est'),
    valLz4Est: document.getElementById('val-lz4-est'),
    valLz4Extra: document.getElementById('val-lz4-extra'),
    valFontEst: document.getElementById('val-font-est'),
    langGrid: document.getElementById('lang-grid'),
    btnLangToggleAll: document.getElementById('btn-lang-toggle-all'),
    langSummary: document.getElementById('lang-summary'),
    langSavingsEst: document.getElementById('lang-savings-est'),
    budgetTitle: document.getElementById('budget-title'),
    freeHighlight: document.getElementById('free-highlight'),
    spaceModeBadge: document.getElementById('space-mode-badge'),
    segUsed: document.getElementById('seg-used'),
    segSaved: document.getElementById('seg-saved'),
    segFree: document.getElementById('seg-free'),
    legUsed: document.getElementById('leg-used'),
    legSaved: document.getElementById('leg-saved'),
    legFree: document.getElementById('leg-free'),
    xipUsedInfo: document.getElementById('xip-used-info'),
    xipFreeInfo: document.getElementById('xip-free-info'),
    xipDeltaInfo: document.getElementById('xip-delta-info'),
    statPower: document.getElementById('stat-power'),
    statPowerDetail: document.getElementById('stat-power-detail'),
    statDma: document.getElementById('stat-dma'),
    statDmaDetail: document.getElementById('stat-dma-detail'),
    resolvedSummary: document.getElementById('resolved-options-summary'),
    buildLockBadge: document.getElementById('build-lock-badge'),
    statusBanner: document.getElementById('status-banner'),
    btnBuild: document.getElementById('btn-build-save'),
    btnFlash: document.getElementById('btn-flash-uart'),
    btnDump: document.getElementById('btn-dump-uart'),
    openWiringBtn: document.getElementById('open-wiring-btn'),
    uartDialog: document.getElementById('uart-dialog'),
    nativePortRow: document.getElementById('native-port-row'),
    portSelect: document.getElementById('serial-port-select'),
    btnRefreshPorts: document.getElementById('btn-refresh-ports'),
    uartPreflightBox: document.getElementById('uart-preflight-box'),
    uartPreflightDetails: document.getElementById('uart-preflight-details'),
    btnDownloadBackup: document.getElementById('btn-download-backup'),
    uartProgressWrap: document.getElementById('uart-progress-wrap'),
    uartProgressLabel: document.getElementById('uart-progress-label'),
    uartProgressPct: document.getElementById('uart-progress-pct'),
    uartProgressBar: document.getElementById('uart-progress-bar'),
    uartLog: document.getElementById('uart-log'),
    dialogRunDump: document.getElementById('dialog-run-dump'),
    dialogRunPreflight: document.getElementById('dialog-run-preflight'),
    dialogRunFlash: document.getElementById('dialog-run-flash'),
    uartStepper: document.getElementById('uart-stepper'),
    step1: document.getElementById('step-1'),
    step3: document.getElementById('step-3'),
  };

  /* ---- Live Flash Space & Hardware Settings ---- */
  function fmtMiB(bytes) {
    return `${(bytes / 1048576).toFixed(2)} MiB`;
  }


  function fmtSizeCompact(bytes) {
    const abs = Math.abs(bytes);
    if (abs >= 1048576) return `${(bytes / 1048576).toFixed(2)} MiB`;
    return `${Math.round(bytes / 1024)} KB`;
  }

  function setMeterSegments(newArc, reclaimed, origFree, totalBudget) {
    const budget = Math.max(1, totalBudget);
    const usedPct = Math.max(0, Math.min(100, (newArc / budget) * 100));
    const savedPct = Math.max(0, Math.min(100 - usedPct, (reclaimed / budget) * 100));
    const freePct = Math.max(0, Math.min(100 - usedPct - savedPct, (origFree / budget) * 100));
    el.segUsed.style.width = `${usedPct.toFixed(2)}%`;
    el.segSaved.style.width = `${savedPct.toFixed(2)}%`;
    el.segFree.style.width = `${freePct.toFixed(2)}%`;
    el.segUsed.dataset.empty = usedPct <= 0.05 ? 'true' : 'false';
    el.segSaved.dataset.empty = reclaimed <= 0 || savedPct <= 0.05 ? 'true' : 'false';
    el.segFree.dataset.empty = origFree <= 0 || freePct <= 0.05 ? 'true' : 'false';
    el.segUsed.title = `ARC2 Firmware: ${fmtMiB(newArc)} (${newArc.toLocaleString()} B · ${usedPct.toFixed(1)}%)`;
    el.segSaved.title = `Reclaimed Space: +${fmtSizeCompact(reclaimed)} (${reclaimed.toLocaleString()} B · ${savedPct.toFixed(1)}%)`;
    el.segFree.title = `Original Stock Free Before Saves: ${fmtMiB(origFree)} (${origFree.toLocaleString()} B · ${freePct.toFixed(1)}%)`;
  }

  function optionsFingerprint(opts) {
    return JSON.stringify({
      profile: opts.profile,
      power_core: Boolean(opts.power_core),
      fine_ui_eco: Boolean(opts.fine_ui_eco),
      compact_arc2: Boolean(opts.compact_arc2),
      wave3_lz4_all_sprites: Boolean(opts.wave3_lz4_all_sprites),
      deflate_sprites: Boolean(opts.deflate_sprites),
      deflate_static_only: Boolean(opts.deflate_static_only),
      lossy_preset: opts.lossy_preset || 'off',
      prune_dead_glyphs: Boolean(opts.prune_dead_glyphs),
      keep_languages: [...opts.keep_languages],
      qol_wake_catchup_fix: Boolean(opts.qol_wake_catchup_fix),
      qol_auto_sitter: Boolean(opts.qol_auto_sitter),
      qol_sitter_day_pass: Boolean(opts.qol_sitter_day_pass),
      qol_wake_shift: Boolean(opts.qol_wake_shift),
      qol_no_sitter_penalty: Boolean(opts.qol_no_sitter_penalty),
      qol_alert_volume: Boolean(opts.qol_alert_volume),
      qol_telemetry_hud: Boolean(opts.qol_telemetry_hud),
      qol_travel_freeze: Boolean(opts.qol_travel_freeze),
      app_totp_vault: Boolean(opts.app_totp_vault),
      app_pico8: Boolean(opts.app_pico8),
      programs: suiteInputs.filter(input => opts['app_'+input.dataset.program]).map(input => input.dataset.program),
      bankRevision,
      totp_pin_enabled: Boolean(opts.totp_pin_enabled),
      totp_pin: opts.totp_pin || '0000',
      totp_utc_off: Number(opts.totp_utc_off ?? -8),
      totp_accounts: (opts.totp_accounts || []).map((a) => `${a.label}:${a.base32_secret}`),
      p8_controls: opts.p8_controls,
      p8_carts: (opts.p8_cart_blobs || []).map((c) => `${c.name}:${c.bytes.length}`),
    });
  }

  function invalidateBuildAndPreflight() {
    if (state.builtArtifact && state.inspection) setStatus('Your settings changed. Save a new copy to apply them.');
    state.builtArtifact = null;
    state.preflightPlan = null;
    renderPreflightBox();
  }

  function hasValidBuiltArtifact() {
    if (!state.builtArtifact || !state.inspection) return false;
    const fp = optionsFingerprint(buildPatchOptions());
    return state.builtArtifact.inputSha256 === state.inspection.sha256 && state.builtArtifact.optionsFingerprint === fp;
  }

  function hasValidPreflightForCurrentBuild() {
    if (!hasValidBuiltArtifact() || !state.preflightPlan) return false;
    const p = state.preflightPlan;
    const bk = state.liveBackups.get(p.unit_fingerprint);
    const matchesArtifact = p.candidate_sha256 === state.builtArtifact.outputSha256 || p.image_sha256 === state.builtArtifact.outputSha256;
    return Boolean(
      matchesArtifact &&
      p.only_changed &&
      p.backup_sha256 &&
      bk &&
      bk.recoveryLocation &&
      bk.sha256 === p.backup_sha256
    );
  }

  function renderResolvedOptionsSummary(opts) {
    const built = hasValidBuiltArtifact();
    const lines = [];
    if (state.inspection) {
      lines.push(state.romName, 'Source SHA-256  ' + state.inspection.sha256);
    }
    for (const box of document.querySelectorAll('.workspace label.opt-pill input:checked')) {
      if (!box.disabled || (box === el.optQolWakeFix && opts.qol_wake_catchup_fix))
        lines.push(box.closest('label').querySelector('.opt-title').textContent);
    }
    if (opts.compact_arc2) {
      const selected = document.querySelector('[data-lossy][aria-pressed=true]');
      lines.push('Colors  ' + selected.textContent);
      if (opts.deflate_sprites) lines.push(opts.deflate_static_only ? 'Deflate  Still images' : 'Deflate  All images');
    }
    lines.push('Languages  ' + opts.keep_languages.join(', '));
    for (const input of suiteInputs) if (opts['app_'+input.dataset.program]) lines.push(input.getAttribute('aria-label'));
    if (opts.app_totp_vault) lines.push('2FA vault · Set up on Tama');
    if (opts.app_pico8) lines.push(...state.p8Carts.map(cart => cart.title));
    if (built) lines.push('Output SHA-256  ' + state.builtArtifact.outputSha256);
    el.resolvedSummary.textContent = lines.join('\n');
    el.buildLockBadge.textContent = built ? 'Save matches' : '';
  }

  function currentUnitBackup() {
    const fp = state.preflightPlan?.unit_fingerprint || state.romUnitFingerprint;
    return fp ? (state.liveBackups.get(fp) || null) : null;
  }

  function updateUartStepper() {
    if (!el.uartStepper) return;
    const canFlash = state.flashDialog && (state.building || canFlashInStudio());
    el.uartStepper.hidden = !canFlash;
    if (!canFlash) return;
    const plan = state.preflightPlan;
    const bk = currentUnitBackup();
    el.step1.classList.toggle('done', Boolean(plan));
    el.step1.classList.toggle('active', !plan);
    el.step3.classList.toggle('active', Boolean(bk?.recoveryLocation && plan));
  }

  function renderPreflightBox() {
    const plan = state.preflightPlan;
    const backup = currentUnitBackup();
    const reviewing = state.flashDialog && Boolean(plan);
    el.dialogRunPreflight.hidden = !state.flashDialog || reviewing;
    el.dialogRunFlash.hidden = !reviewing;
    el.dialogRunFlash.textContent = plan?.sectors_to_write === 0 ? 'Finish on Tama' : 'Install update';
    el.btnDownloadBackup.hidden = !backup;
    el.uartPreflightBox.hidden = !backup;
    updateUartStepper();
    if (!backup) return;
    document.getElementById('update-summary').textContent = reviewing
      ? (plan.sectors_to_write ? `${plan.sectors_to_write.toLocaleString()} sectors to update` : 'Your Tama already has this update')
      : 'Recovery copy';
    el.btnDownloadBackup.textContent = backup.recoveryLocation ? 'Download recovery copy' : 'Save recovery copy';
    document.getElementById('update-settings').textContent = reviewing ? document.getElementById('selected-options').textContent.trim() : '';
    document.getElementById('backup-status').textContent = backup.recoveryLocation
      ? `Full recovery copy saved ${backup.recoveryLocation}.`
      : 'Save the recovery copy to enable installation.';
    el.uartPreflightDetails.textContent = [backup.filename, `Backup SHA-256  ${backup.sha256}`, ...(reviewing ? [
      `${plan.device.edition_name} · ${Number(plan.device.baud_rate).toLocaleString()} baud`,
      `Device save SHA-256  ${plan.protected_before.saves_sha256}`,
      `Target SHA-256  ${plan.image_sha256}`,
    ] : [])].join('\n');
  }

  function refreshImpactStats(opts) {
    // v1.6 retains stock 96 MHz PLL clock (12 MHz IHRC disabled until verified on silicon).
    el.statPower.textContent = opts.power_core ? 'On' : 'Off';
    el.statPowerDetail.textContent = opts.power_core ? '96 MHz stock clock' : 'Stock clock';
    el.statPower.title = opts.power_core
      ? 'Adaptive WFI sleep, 93.3% SAR ADC hardware gating, and ST7735S IDMON on stock 96 MHz clock.'
      : 'Stock power behavior retained in this build.';

    const oneStripSavings = 100 * (1 - 1 / 32);
    el.statDma.textContent = opts.power_core ? `${oneStripSavings.toFixed(1)}%` : 'Off';
    el.statDmaDetail.textContent = opts.power_core ? 'This applies when one of 32 strips changes.' : 'Full frames';
    el.statDma.title = opts.power_core
      ? 'One changed strip sends 1/32 of a full frame. Savings depend on how many rows the update covers.'
      : 'The stock LCD path sends full frames.';
  }

  const tabs = document.querySelectorAll('.workspace nav button');
  for (const tab of tabs) tab.onclick = () => {
    for (const button of tabs) {
      button.setAttribute('aria-pressed', String(tab === button));
      document.getElementById(button.getAttribute('aria-controls')).hidden = tab !== button;
    }
    refreshUI();
  };

  const suiteInputs = [...document.querySelectorAll('[data-program]')];
  const banks = {};
  let bankRevision = 0;
  let previewKey = null;
  async function refreshPreview() {
    const preview = document.getElementById('preview');
    const list = document.getElementById('comparisons');
    const status = document.getElementById('scan-status');
    const analyzer = state.spaceAnalyzer;
    preview.hidden = !state.compactArc2 || state.inspection?.wave !== 'Wave3' || !analyzer;
    if (preview.hidden) { previewKey = null; list.replaceChildren(); return; }
    if (document.getElementById('storage').hidden) return;
    if (!analyzer.isWarmed()) {
      status.textContent = 'Studio is preparing the images…';
      list.replaceChildren();
      return;
    }
    const choice = state.analyzerToken + '/' + state.lossyPreset;
    if (choice === previewKey?.choice) return;
    const key = {choice};
    previewKey = key;
    list.replaceChildren();
    try {
      status.textContent = 'Checking gameplay captures…';
      const results = state.neonLayout ? await analyzer.gameplayFrames(state.lossyPreset) : [];
      if (key !== previewKey) return;
      if (!results.length) { status.textContent = 'No verified gameplay captures for this firmware.'; return; }

      const selector = document.createElement('select');
      selector.setAttribute('aria-label', 'Image to compare');
      const pair = document.createElement('div');
      pair.className = 'comparison';
      const items = [];
      const thumbnails = document.createElement('div');
      thumbnails.className = 'preview-thumbnails';
      thumbnails.setAttribute('role', 'group');
      thumbnails.setAttribute('aria-label', 'All examples');
      function group(title, examples) {
        examples.forEach((item,i) => {
          selector.add(new Option(title + ' · ' + item.id, items.length));
          items.push(item);
        });
      }
      function draw() {
        const item = items[selector.selectedIndex];
        Array.from(thumbnails.children).forEach((button, index) => {
          button.setAttribute('aria-pressed', String(index === selector.selectedIndex));
        });
        pair.replaceChildren();
        for (const original of [true,false]) {
          const figure = document.createElement('figure');
          const canvas = document.createElement('canvas');
          canvas.width = canvas.height = 128;
          canvas.getContext('2d').putImageData(new ImageData(original ? item.before : item.after,128,128),0,0);
          const caption = document.createElement('figcaption');
          caption.textContent = original ? 'Original' : document.querySelector('[data-lossy][aria-pressed=true]').textContent;
          canvas.setAttribute('aria-label', caption.textContent + ' image ' + item.id);
          figure.append(canvas, caption);
          pair.append(figure);
        }
        const count = item.changed.toLocaleString();
        status.textContent = `Compared ${results.length} full screens captured in Capybara. ` +
          (item.changed ? `${count} of 16,384 pixels changed.` : 'No visible changes in this frame.');
      }
      // Show different moments instead of several near-identical zoom steps.
      const families = [['Planet zoom','Orbit'],['Field','Resting','Field dial'],['Sleeping','Shore','Close-up'],['Shop','Mini games']];
      const seen = new Set();
      const largest = results.filter(r => {
        const family = families.find(f => f.includes(r.id)) || r;
        if (!r.error || seen.has(family)) return false;
        seen.add(family);
        return true;
      }).slice(0,3);
      group('Most changed', largest);
      const everyday = ['Planet','Field dial','Mini games','Travel','Resting','Sleeping','Shore','Shop']
        .map(id => results.find(r => r.id === id)).filter(r => r && !largest.includes(r));
      group('Everyday', everyday.slice(0,7-largest.length));
      items.forEach((item, i) => {
        const button = document.createElement('button');
        button.type = 'button';
        button.title = selector.options[i].text;
        button.setAttribute('aria-label', button.title);
        button.onclick = () => { selector.selectedIndex = i; draw(); };
        const canvas = document.createElement('canvas');
        canvas.width = canvas.height = 128;
        canvas.setAttribute('aria-hidden', 'true');
        canvas.getContext('2d').putImageData(new ImageData(item.after,128,128),0,0);
        button.append(canvas);
        thumbnails.append(button);
      });
      const controls = document.createElement('div');
      controls.className = 'preview-controls';
      function step(amount, label) {
        const button = document.createElement('button');
        button.type = 'button';
        button.textContent = amount < 0 ? '‹' : '›';
        button.setAttribute('aria-label', label);
        button.onclick = () => {
          selector.selectedIndex = (selector.selectedIndex + items.length + amount) % items.length;
          draw();
        };
        return button;
      }
      controls.append(step(-1, 'Previous image'), selector, step(1, 'Next image'));
      selector.onchange = draw;
      list.append(thumbnails, controls, pair);
      draw();
    } catch (error) {
      if (key === previewKey) status.textContent = 'Image comparison failed. ' + error.message;
    }
  }

  function refreshUI() {
    maxButton.disabled = state.inspection?.wave === 'MyLab';
    const max = !maxButton.disabled && state.powerCore && state.fineUiEco &&
      !state.compactArc2 && !state.pruneFonts && state.keepLangs.size === ALL_LANGS.length && maxFlags.every(key => state[key]);
    maxButton.setAttribute('aria-pressed', String(max));

    const keptArr = ALL_LANGS.filter((c) => state.keepLangs.has(c));
    const fallback = keptArr.includes('EN') ? 'EN' : keptArr[0];
    const opts = buildPatchOptions();

    if (keptArr.length === 9) {
      el.langSummary.textContent = 'Studio keeps all nine languages.';
    } else {
      el.langSummary.innerHTML = `Studio uses ${fallback} for omitted languages.`;
    }

    const choices = [];
    if (opts.power_core) choices.push(opts.fine_ui_eco ? 'Power and ECO' : 'Power');
    if (opts.compact_arc2) choices.push(opts.lossy_preset === 'off' ? 'Lossless' : 'Reduced colors');
    if (opts.prune_dead_glyphs) choices.push('Reduced fonts');
    const careCount = Object.entries(opts).filter(([key,value]) => key.startsWith('qol_') && value).length;
    if (careCount) choices.push(careCount + (careCount === 1 ? ' care option' : ' care options'));
    if (opts.app_pico8) choices.push(opts.p8_cart_blobs.length + (opts.p8_cart_blobs.length === 1 ? ' cartridge' : ' cartridges'));
    const enabled = suiteInputs.filter(input => opts['app_'+input.dataset.program]);
    if (enabled.length) choices.push(enabled.length + (enabled.length === 1 ? ' extra program' : ' extra programs'));
    if (opts.app_totp_vault) choices.push('Two-factor codes');
    if (keptArr.length < 9) choices.push(keptArr.join(', '));
    document.getElementById('selected-options').textContent = choices.join(' · ');
    refreshImpactStats(opts);
    const isMylab = state.inspection?.wave === 'MyLab';
    el.optFineUi.disabled = !state.powerCore;
    const limited = !state.compactArc2 || (state.inspection && state.inspection.wave !== 'Wave3');
    el.optWave3Lz4.disabled = limited;
    el.rowWave3Lz4.classList.toggle('disabled', !state.compactArc2);
    if (el.optDeflateSprites) {
      el.optDeflateSprites.disabled = limited;
      document.getElementById('row-deflate-all').hidden = limited || !state.deflateSprites;
      if (!state.deflateSprites) document.getElementById('opt-deflate-all').checked = false;
      el.rowDeflateSprites.classList.toggle('disabled', !state.compactArc2);
      el.valDeflateEst.textContent = state.compactArc2 && state.deflateSprites ? 'Build to measure' : 'Off';
    }
    if (el.rowLossyPreset) el.rowLossyPreset.classList.toggle('disabled', !state.compactArc2);
    if (el.lossySeg) {
      el.lossySeg.querySelectorAll('[data-lossy]').forEach((b) => {
        const active = b.dataset.lossy === state.lossyPreset;
        b.classList.toggle('active', active);
        b.setAttribute('aria-pressed', String(active));
        b.disabled = limited;
      });
    }
    document.querySelectorAll('[data-preset]').forEach((button) => {
      button.classList.toggle('active', !max && state.compactArc2 && button.dataset.preset === state.profile);
    });
    syncQolControls(isMylab);

    let sp;
    let buildError = false;
    if (state.spaceAnalyzer && state.inspection) {
      try {
        sp = state.spaceAnalyzer.compute(opts, opts.app_pico8 ? bankSize() : 0);
      } catch (err) {
        buildError = true;
        setStatus(err.message || String(err), 'error');
      }
    }
    if (sp) {
      const layout = sp.xip_layout;
      if (opts.app_pico8 && layout) renderP8Budget(layout.cartCapacity);
      if (layout && layout.used > layout.capacity) {
        buildError = true;
        setStatus('Programs exceed code space by ' + fmtSizeCompact(layout.used - layout.capacity) +
          '. Remove a cartridge, deck or clip.', 'error');
      } else if (el.statusBanner.textContent.startsWith('Programs exceed code space by ')) {
        setStatus('Choose your settings, then save a copy or prepare an update.');
      }
      const lz4Supported = sp.has_lz4_sprites;

      const arc2BaseSaved = sp.sec0_bytes_saved + sp.sec1_rle_bytes_saved + sp.sec1_dedup_bytes_saved;
      const prefix = sp.exact ? '' : '~';
      el.valArc2Est.textContent = state.compactArc2 ? `${prefix}+${fmtSizeCompact(arc2BaseSaved)}` : 'Off';
      if (!lz4Supported) {
        el.valLz4Est.textContent = 'Wave 3 only';
      } else if (!state.compactArc2) {
        el.valLz4Est.textContent = 'Off';
      } else {
        el.valLz4Est.textContent = `${prefix}+${fmtSizeCompact(sp.sec1_lz4_bytes_saved)}`;
      }
      el.valLz4Extra.textContent = lz4Supported && state.compactArc2 && !state.wave3Lz4All && sp.char_lz4_extra_saved > 0
        ? `${prefix}+${fmtSizeCompact(sp.char_lz4_extra_saved)} more`
        : '';
      el.valFontEst.textContent = state.pruneFonts ? `+${fmtSizeCompact(sp.sec1_font_bytes_saved)}` : 'Off';
      if (el.valLossyEst) {
        if (!lz4Supported) el.valLossyEst.textContent = 'Wave 3 only';
        else if (!state.compactArc2 || state.lossyPreset === 'off') el.valLossyEst.textContent = 'Off';
        else el.valLossyEst.textContent = `~+${fmtSizeCompact(sp.sec1_lossy_bytes_saved || 0)}`;
      }
      el.langSavingsEst.innerHTML = `Reclaims <strong>+${fmtSizeCompact(sp.sec2_lang_bytes_saved + sp.sec1_font_bytes_saved)}</strong> (strings + glyphs)`;

      const reclaimedPos = Math.max(0, sp.arc2_reclaimed_bytes);
      el.budgetTitle.textContent = `${sp.mylab ? 'MyLab flash' : 'Flash'} space before saves (${fmtMiB(sp.flash_budget_bytes)})`;
      el.freeHighlight.textContent = `${prefix}${fmtMiB(sp.free_flash_before_saves)} free`;
      if (sp.exact) {
        el.spaceModeBadge.textContent = 'Exact';
        el.spaceModeBadge.className = 'meter-badge';
      } else {
        el.spaceModeBadge.textContent = sp.warming ? `Measuring ${sp.warmProgress}%` : 'Estimating';
        el.spaceModeBadge.className = 'meter-badge measuring';
      }

      setMeterSegments(sp.new_arc2_bytes, reclaimedPos, sp.orig_free_bytes, sp.flash_budget_bytes);
      el.legUsed.textContent = `${prefix}${fmtMiB(sp.new_arc2_bytes)}`;
      el.legSaved.textContent = `${prefix}+${fmtSizeCompact(reclaimedPos)}`;
      el.legFree.textContent = fmtMiB(sp.orig_free_bytes);

      const xipFreeAfter = Math.max(0, sp.xip_slack_total_bytes - sp.xip_slack_added_bytes);
      el.xipUsedInfo.textContent = sp.xip_slack_added_bytes > 0
        ? `+${fmtSizeCompact(sp.xip_slack_added_bytes)}`
        : '0 B';
      el.xipFreeInfo.textContent = fmtSizeCompact(xipFreeAfter);
      const netPrefix = sp.total_space_saved_bytes >= 0 ? '+' : '';
      el.xipDeltaInfo.textContent = `${prefix}${netPrefix}${fmtSizeCompact(sp.total_space_saved_bytes)}`;
      const breakdown = document.getElementById('storage-layout');
      const entries = [
        ['Flash image', window.ParadiseEcoEngine.ROM_SIZE],
        ['Save region', window.ParadiseEcoEngine.ROM_SIZE - sp.save_area_start],
        ['Resource archive', sp.exact ? sp.new_arc2_bytes : state.builtArtifact?.report?.new_arc2_bytes],
        ['Resource space remaining', sp.exact ? sp.free_flash_before_saves : state.builtArtifact?.report?.free_flash_before_saves],
        ['Stock XIP footprint', state.inspection.xip_used_bytes],
        ['ECO executable', layout ? layout.payload + layout.prefix : 0],
        ['Program font', layout?.font || 0], ['PICO-8 bank', layout?.p8 || 0],
        ['Flashcard deck', layout?.anki || 0], ['Media clip', layout?.media || 0],
        ['App bank padding', layout?.padding || 0], ['Code space remaining', xipFreeAfter],
      ];
      breakdown.replaceChildren(...entries.flatMap(([key, amount]) => {
        const term = document.createElement('dt');
        const value = document.createElement('dd');
        term.textContent = key;
        value.textContent = Number.isFinite(amount) ? amount.toLocaleString() + ' B' : 'Build to measure';
        return [term, value];
      }));
    }
    document.querySelector('.meter-block').hidden = !sp;
    for (const node of document.querySelectorAll('.opt-savings, #lang-savings-est')) node.hidden = !sp || !sp.exact;
    if (sp && !sp.exact) {
      for (const node of document.querySelectorAll('.meter-track, .legend, .xip-meta')) node.hidden = true;
      el.freeHighlight.textContent = hasValidBuiltArtifact() ? fmtMiB(state.builtArtifact.report.free_flash_before_saves) + ' free' : 'Pending';
      el.spaceModeBadge.textContent = hasValidBuiltArtifact() ? 'Built' : sp.warming ? 'Measuring ' + sp.warmProgress + '%' : 'Build for final size';
    } else {
      for (const node of document.querySelectorAll('.meter-track, .legend, .xip-meta')) node.hidden = false;
    }
    const night = document.getElementById('night-note');
    night.hidden = !opts.fine_ui_eco || state.inspection?.wave !== 'Wave3' || state.inspection.already_patched;
    night.textContent = state.neonLayout ? 'Download works at bedtime. During sitter care, hold the dial for Settings. Press C at the top of Settings to return to care.' : 'Nighttime Download is unavailable for this firmware revision.';
    refreshPreview();

    state.buildError = buildError || (opts.app_totp_vault && opts.totp_pin_enabled && !/^\d{4}$/.test(opts.totp_pin));
    renderResolvedOptionsSummary(opts);
    renderPreflightBox();
    el.btnBuild.disabled = state.building || !state.romBytes || state.buildError || Boolean(state.inspection?.already_patched);
    el.btnFlash.disabled = !canFlashInStudio();
    el.dialogRunPreflight.disabled = state.uartBusy || !canFlashInStudio();
    el.dialogRunFlash.disabled = state.uartBusy || !canFlashInStudio() || !hasValidPreflightForCurrentBuild();
  }

  function setStatus(msg, kind = '') {
    el.statusBanner.className = 'status-banner' + (kind ? ` ${kind}` : '');
    el.statusBanner.textContent = msg;
  }

  function setUartLog(msg, kind = '') {
    el.uartLog.className = 'uart-log' + (kind ? ` ${kind}` : '');
    el.uartLog.textContent = msg;
  }

  function buildPatchOptions() {
    const isMylab = state.inspection?.wave === 'MyLab';
    const programs = !state.inspection || state.inspection.wave === 'Wave3';
    return {
      profile: state.profile,
      power_core: state.powerCore,
      fine_ui_eco: state.fineUiEco,
      compact_arc2: state.compactArc2,
      wave3_lz4_all_sprites: state.wave3Lz4All,
      deflate_sprites: !isMylab && state.compactArc2 && state.deflateSprites,
      deflate_static_only: state.deflateSprites && !document.getElementById('opt-deflate-all').checked,
      lossy_preset: state.compactArc2 ? state.lossyPreset : 'off',
      prune_dead_glyphs: state.pruneFonts,
      keep_languages: ALL_LANGS.filter((c) => state.keepLangs.has(c)),
      qol_wake_catchup_fix: !isMylab && state.qolWakeFix,
      qol_auto_sitter: !isMylab && state.qolAutoSitter,
      qol_sitter_day_pass: !isMylab && state.qolDayPass,
      qol_wake_shift: !isMylab && state.qolWakeShift,
      qol_no_sitter_penalty: !isMylab && state.qolNoPenalty,
      qol_alert_volume: !isMylab && state.qolAlertVolume,
      qol_telemetry_hud: !isMylab && state.qolTelemetryHud,
      qol_travel_freeze: !isMylab && state.qolTravelFreeze,
      ...Object.fromEntries(suiteInputs.map(input => ['app_'+input.dataset.program,programs && state.fineUiEco && input.checked])),
      ...Object.fromEntries(Object.entries(banks).filter(([key]) => state.fineUiEco && document.getElementById('app-'+key).checked)
        .map(([key,bytes]) => [key+'_bank_bytes',isTauri ? Array.from(bytes) : bytes])),
      app_totp_vault: programs && state.fineUiEco && state.appTotp,
      app_pico8: programs && state.fineUiEco && state.appPico8,
      totp_pin_enabled: false, totp_pin: '0000', totp_accounts: [],
      totp_utc_off: 0,
      p8_controls: state.p8Carts.map(c => [...c.controls]),
      p8_cart_blobs: state.p8Carts.map((c) => ({ name: c.name, bytes: c.rawBytes })),
    };
  }

  function anyQolInState() {
    return Boolean(
      state.qolWakeFix || state.qolAutoSitter || state.qolDayPass || state.qolWakeShift ||
      state.qolNoPenalty || state.qolAlertVolume || state.qolTelemetryHud || state.qolTravelFreeze
    );
  }

  function syncQolControls(isMylab) {
    el.qolCard.classList.toggle('qol-disabled', Boolean(isMylab));
    el.qolMylabNote.hidden = !isMylab;
    const anyQol = anyQolInState();
    const isBalanced =
      state.qolWakeFix &&
      state.qolAutoSitter &&
      state.qolDayPass &&
      state.qolWakeShift &&
      !state.qolNoPenalty &&
      state.qolAlertVolume &&
      state.qolTelemetryHud &&
      state.qolTravelFreeze;
    el.btnQolBalanced.classList.toggle('active', !isMylab && isBalanced);
    el.btnQolOff.classList.toggle('active', !isMylab && !anyQol);
    el.btnQolBalanced.disabled = Boolean(isMylab);
    el.btnQolOff.disabled = Boolean(isMylab);

    for (const box of document.querySelectorAll('#qol-pill-list input')) box.disabled = isMylab;
    el.optQolWakeFix.disabled = isMylab || state.qolAutoSitter;
    el.optQolWakeFix.checked = state.qolWakeFix;
    document.getElementById('sitter-dependency').hidden = isMylab || !state.qolAutoSitter;
    el.optQolAutoSitter.checked = state.qolAutoSitter;
    el.optQolDayPass.checked = state.qolDayPass;
    el.optQolWakeShift.checked = state.qolWakeShift;
    el.optQolNoPenalty.checked = state.qolNoPenalty;
    el.optQolAlertVolume.checked = state.qolAlertVolume;
    el.optQolTelemetryHud.checked = state.qolTelemetryHud;
    el.optQolTravelFreeze.checked = state.qolTravelFreeze;
    const unsupported = state.inspection && state.inspection.wave !== 'Wave3';
    for (const input of suiteInputs) {
      input.disabled = !!unsupported;
      if (unsupported) input.checked = false;
      const row = document.getElementById('bank-'+input.dataset.program);
      if (row) row.hidden = !input.checked;
    }
    if (unsupported) state.appTotp = state.appPico8 = false;
    if (el.programsCard) el.programsCard.classList.toggle('qol-disabled', Boolean(unsupported));
    if (el.programsMylabNote) el.programsMylabNote.hidden = !unsupported;
    if (el.optAppTotp) { el.optAppTotp.disabled = Boolean(unsupported); el.optAppTotp.checked = state.appTotp; }
    if (el.optAppPico8) { el.optAppPico8.disabled = Boolean(unsupported); el.optAppPico8.checked = state.appPico8; }
    if (el.pico8ConfigPanel) el.pico8ConfigPanel.hidden = Boolean(unsupported) || !state.appPico8;
    renderP8Budget();
  }

  function clearMenuBackedQol() {
    state.qolAutoSitter = false;
    state.qolWakeShift = false;
    state.qolAlertVolume = false;
    state.qolTelemetryHud = false;
    state.qolTravelFreeze = false;
    for (const input of suiteInputs) input.checked = false;
    state.appTotp = false;
    state.appPico8 = false;
  }

  function ensureFineUiForQol() {
    if (!state.fineUiEco) {
      state.profile = 'safe_max_v3';
      state.powerCore = true;
      state.fineUiEco = true;
      el.optPower.checked = true;
      el.optFineUi.checked = true;
    }
  }

  function resetDropzoneUi() {
    el.dropzone.classList.remove('loaded');
    el.romName.textContent = 'Open or drop a .bin file';
    el.romMeta.textContent = 'Paradise or MyLab · 16 MiB';
    el.waveTag.textContent = '';
    el.waveTag.classList.remove('ok');
  }

  /* ---- ROM Loading & Inspection ---- */
  const upgrade = document.getElementById('upgrade');
  const saveSource = document.getElementById('save-source');
  const rememberRom = document.getElementById('remember-rom');
  const forgetRom = document.getElementById('forget-rom');
  const useRemembered = document.getElementById('use-remembered');
  let rememberedRom;
  let originalSource;
  let storage;

  function studioFiles(mode, operation) {
    storage ??= new Promise((resolve, reject) => {
      const open = indexedDB.open('paradise-eco-studio', 1);
      open.onupgradeneeded = () => open.result.createObjectStore('files');
      open.onsuccess = () => {
        open.result.onversionchange = () => { open.result.close(); storage = null; };
        resolve(open.result);
      };
      open.onerror = () => reject(open.error);
    });
    return storage.then(db => new Promise((resolve, reject) => {
      const tx = db.transaction('files', mode);
      const request = operation(tx.objectStore('files'));
      tx.oncomplete = () => resolve(request.result);
      tx.onabort = () => reject(tx.error);
    }));
  }

  function renderRememberedRom() {
    rememberRom.hidden = !originalSource || originalSource.sha256 === rememberedRom?.sha256;
    forgetRom.hidden = !rememberedRom;
    useRemembered.hidden = !rememberedRom || originalSource?.sha256 === rememberedRom.sha256;
    if (rememberedRom) useRemembered.textContent = `Use ${rememberedRom.name}`;
  }

  const journalKey = 'interrupted-update';
  const resumeUpdate = document.getElementById('resume-update');
  const runResume = document.getElementById('dialog-run-resume');

  async function refreshJournal() {
    if (isTauri) return null;
    const entry = await studioFiles('readonly', store => store.get(journalKey));
    resumeUpdate.hidden = !entry;
    return entry;
  }

  function withBrowserFlashLock(task) {
    if (!navigator.locks) return task();
    return navigator.locks.request('paradise-eco-flash', {ifAvailable:true}, lock => {
      if (!lock) throw new Error('Studio is updating a Tama in another tab.');
      return task();
    });
  }

  async function refreshRecoveryList() {
    const list = document.getElementById('recovery-list');
    const keys = await studioFiles('readonly', store => store.getAllKeys(IDBKeyRange.bound('backup:', 'backup;')));
    list.replaceChildren();
    for (const key of keys.reverse()) {
      const row = document.createElement('div');
      const name = key.slice('backup:'.length);
      const download = document.createElement('button');
      download.type = 'button';
      download.className = 'mini-chip';
      download.textContent = name;
      download.onclick = async () => {
        try {
          const saved = await studioFiles('readonly', store => store.get(key));
          if (!saved || await window.ParadiseEcoFlash.sha256Hex(saved.bytes) !== saved.sha256)
            throw new Error('This recovery copy failed its integrity check.');
          await savePatchedRom(saved.bytes, name);
        } catch (error) { setStatus(error.message, 'error'); }
      };
      const remove = document.createElement('button');
      remove.type = 'button';
      remove.className = 'mini-chip';
      remove.textContent = 'Remove local copy';
      remove.onclick = async () => {
        if (!window.confirm(`Remove the Studio copy of ${name}?`)) return;
        try {
          const removed = await studioFiles('readwrite', store => {
            const request = store.get(journalKey);
            request.onsuccess = () => {
              if (request.result?.backupKey !== key) store.delete(key);
            };
            return request;
          });
          if (removed?.backupKey === key) throw new Error('This copy belongs to an interrupted update. Keep it for recovery.');
          for (const b of state.liveBackups.values()) if (b.filename === name && b.recoveryLocation === 'in Studio') b.recoveryLocation = null;
          await refreshRecoveryList();
          refreshUI();
        } catch (error) { setStatus(error.message, 'error'); }
      };
      row.append(download, remove);
      list.append(row);
    }
    document.getElementById('recovery-files').hidden = !keys.length;
  }

  async function openRememberedRom() {
    if (state.uartBusy || !rememberedRom) return;
    await loadRomBytes(rememberedRom.bytes, rememberedRom.name);
  }

  rememberRom.onclick = async () => {
    const entry = originalSource;
    if (!entry) return;
    rememberRom.disabled = forgetRom.disabled = true;
    try {
      await studioFiles('readwrite', store => store.put(entry, 'original'));
      rememberedRom = entry;
      setStatus(`Studio will reopen ${entry.name} on this computer.`, 'success');
    } catch (error) {
      setStatus('Studio could not remember the original file. ' + error.message, 'error');
    } finally {
      rememberRom.disabled = forgetRom.disabled = false;
      renderRememberedRom();
    }
  };
  forgetRom.onclick = async () => {
    try {
      await studioFiles('readwrite', store => store.delete('original'));
      rememberedRom = null;
      renderRememberedRom();
      setStatus('Studio removed the remembered original.');
    } catch (error) { setStatus(error.message, 'error'); }
  };
  useRemembered.onclick = openRememberedRom;

  const stockFile = document.getElementById('stock-file');
  const chooseStock = document.getElementById('choose-stock');
  chooseStock.onclick = () => stockFile.click();
  stockFile.onchange = async () => {
    const file = stockFile.files[0];
    stockFile.value = '';
    if (!file || !state.inspection?.already_patched || state.uartBusy) return;
    const token = state.analyzerToken;
    chooseStock.disabled = true;
    setStatus('Checking the original file against the backup…');
    try {
      const stock = new Uint8Array(await file.arrayBuffer());
      const base = await window.ParadiseEcoEngine.inspectRom(stock);
      if (token !== state.analyzerToken || state.uartBusy) return;
      const copy = window.ParadiseEcoEngine.withBackupSave(stock, base, state.romBytes, state.inspection);
      await loadRomBytes(copy, file.name, state.romName, {bytes: stock, name: file.name, sha256: base.sha256});
    } catch (error) {
      if (token === state.analyzerToken) setStatus(error.message, 'error');
    } finally {
      chooseStock.disabled = false;
    }
  };

  async function loadRomBytes(readBytes, name, backupName, original = null) {
    if (state.uartBusy && typeof readBytes === 'function') return;
    upgrade.hidden = true;
    saveSource.textContent = 'Studio keeps your original files and the save on your Tama.';
    const token = ++state.analyzerToken;
    state.romBytes = null;
    state.romName = '';
    originalSource = null;
    renderRememberedRom();
    resetDropzoneUi();
    state.romUnitFingerprint = null;
    state.inspection = null;
    invalidateBuildAndPreflight();
    refreshUI();
    el.btnBuild.disabled = el.btnFlash.disabled = el.dialogRunFlash.disabled = true;
    try {
      if (state.spaceAnalyzer) {
        state.spaceAnalyzer.cancel();
        state.spaceAnalyzer = null;
      }
      setStatus(`Inspecting ${name}…`);
      const bytes = typeof readBytes === 'function' ? new Uint8Array(await readBytes()) : readBytes;
      if (token !== state.analyzerToken) return;
      let insp;
      if (isTauri) {
        insp = await tauriInvoke('inspect_rom_bytes', { rom: Array.from(bytes) });
      } else {
        insp = await window.ParadiseEcoEngine.inspectRom(bytes);
      }
      if (token !== state.analyzerToken) return;
      let unitFp = null;
      if (insp.wave !== 'MyLab' && bytes.length === 0x1000000) {
        const bpSha = await window.ParadiseEcoFlash.sha256Hex(bytes.subarray(0, 0x11000));
        const dpdSha = await window.ParadiseEcoFlash.sha256Hex(bytes.subarray(0x110000, 0x111000));
        unitFp = `${bpSha}:${dpdSha}`;
      }
      if (token !== state.analyzerToken) return;
      if (!insp.already_patched) state.spaceAnalyzer = window.ParadiseEcoEngine.createSpaceAnalyzer(bytes);
      const neonLayout = insp.wave === 'Wave3' && await window.ParadiseEcoEngine.supportsNightDownload(bytes);
      if (token !== state.analyzerToken) return;
      if (insp.wave !== 'Wave3') {
        state.wave3Lz4All = el.optWave3Lz4.checked = false;
        state.deflateSprites = el.optDeflateSprites.checked = false;
        state.lossyPreset = 'off';
      }
      state.neonLayout = neonLayout;
      state.romBytes = bytes;
      state.romName = name;
      state.romUnitFingerprint = unitFp;
      state.inspection = insp;
      invalidateBuildAndPreflight();

      el.dropzone.classList.add('loaded');
      el.romName.textContent = `${name} · ${insp.edition}`;
      el.romMeta.textContent = `16 MiB · ${insp.language_count} languages · ${fmtMiB(insp.free_flash_before_saves)} free`;
      el.waveTag.textContent = insp.wave_label.toUpperCase();
      el.waveTag.classList.toggle('ok', !insp.already_patched);

      if (insp.already_patched) {
        if (rememberedRom && insp.wave !== 'MyLab') {
          try {
            const base = await window.ParadiseEcoEngine.inspectRom(rememberedRom.bytes);
            if (token !== state.analyzerToken) return;
            const copy = window.ParadiseEcoEngine.withBackupSave(rememberedRom.bytes, base, bytes, insp);
            await loadRomBytes(copy, rememberedRom.name, name, rememberedRom);
            return;
          } catch {
            // A different unit needs its own original.
          }
        }
        upgrade.hidden = insp.wave === 'MyLab';
        setStatus(upgrade.hidden ? 'Open an original MyLab file. Studio cannot rebuild a modified MyLab image.' : 'Studio needs the original firmware to rebuild this backup.');
        refreshUI();
        return;
      } else {
        originalSource = original || {bytes, name, sha256: insp.sha256};
        renderRememberedRom();
        saveSource.textContent = `A firmware export includes the save from ${backupName || name}. ` +
          (insp.wave === 'MyLab' ? 'MyLab supports file export only.' :
            'Update Tama keeps the progress currently on your device, including when you update an existing Eco installation.');
        setStatus('Choose your settings, then save a copy or prepare an update.');
      }
      refreshUI();

      // Run chunked background sprite analysis so the size bar becomes 0-byte exact
      let lastUiPct = -10;
      state.spaceAnalyzer.warmUp((pct) => {
        if (token !== state.analyzerToken) return;
        if (pct === 100 || pct - lastUiPct >= 10) {
          lastUiPct = pct;
          refreshUI();
        }
      }).catch(error => {
        if (token === state.analyzerToken) {
          document.getElementById('scan-status').textContent = 'Could not analyze images.';
          setStatus('Image analysis failed. ' + error.message, 'error');
        }
      });
    } catch (err) {
      if (token !== state.analyzerToken) return;
      state.romBytes = null;
      state.romName = '';
      state.romUnitFingerprint = null;
      state.inspection = null;
      invalidateBuildAndPreflight();
      resetDropzoneUi();
      refreshUI();
      const message = String(err.message || err);
      const archiveFailure = /ARC2|resource archive/i.test(message);
      setStatus(archiveFailure
        ? 'The graphics archive in this backup failed verification. Keep this copy and open an earlier intact backup or the original firmware.'
        : `Studio could not open the file. ${message}`, 'error');
    }
  }

  /* ---- Patch Execution (Native Rust via Tauri OR Pure Browser JS) ---- */
  async function runPatchBuild() {
    if (!state.romBytes || !state.inspection) throw new Error('Load or dump a 16 MiB ROM first.');
    const token = state.analyzerToken;
    const inputSha = state.inspection.sha256;
    const romSnapshot = state.romBytes;
    const opts = buildPatchOptions();
    const fp = optionsFingerprint(opts);
    if (state.building) throw new Error('A build is already running.');
    state.building = true;
    setStatus('Building and checking the ROM…');
    el.btnBuild.disabled = true;
    el.btnFlash.disabled = true;

    try {
      await new Promise(resolve => setTimeout(resolve, 24));
      const t0 = performance.now();
      let patchedBytes, report;
      if (isTauri) {
        const res = await tauriInvoke('patch_rom_bytes', { rom: Array.from(romSnapshot), opts: { ...opts, p8_cart_blobs: opts.p8_cart_blobs.map(c => [c.name, Array.from(c.bytes)]) } });
        patchedBytes = new Uint8Array(res.patched);
        report = res.report;
      } else {
        const res = await window.ParadiseEcoEngine.patchRom(romSnapshot, opts);
        patchedBytes = res.patched;
        report = res.report;
      }
      if (
        token !== state.analyzerToken ||
        !state.inspection ||
        state.inspection.sha256 !== inputSha ||
        optionsFingerprint(buildPatchOptions()) !== fp
      ) {
        throw new Error('ROM or settings changed while building; stale build discarded.');
      }
      const start = state.inspection.save_area_start;
      if (!Number.isInteger(start) || start <= 0 || start >= romSnapshot.length ||
          patchedBytes.length !== romSnapshot.length ||
          !romSnapshot.subarray(start).every((byte, i) => patchedBytes[start+i] === byte))
        throw new Error('The save check failed. Studio stopped the build.');
      const ms = Math.round(performance.now() - t0);
      state.builtArtifact = {
        inputSha256: inputSha,
        optionsFingerprint: fp,
        outputSha256: report.output_sha256,
        patchedBytes,
        report,
      };
      state.preflightPlan = null;
      setStatus(
        `Studio built the ${report.edition} file in ${ms} ms. The save matches your source.`,
        'success'
      );
      refreshUI();
      return { patchedBytes, report };
    } finally {
      state.building = false;
      el.btnBuild.disabled = state.building || !state.romBytes || state.buildError || Boolean(state.inspection?.already_patched);
      el.btnFlash.disabled = !canFlashInStudio();
    }
  }

  function suggestedOutputName() {
    const base = (state.romName || 'Paradise').replace(/\.bin$/i, '');
    const langs = ALL_LANGS.filter((c) => state.keepLangs.has(c));
    const langTag = langs.length === 9 ? 'ALL9' : langs.join('-');
    return `${base}_Eco_${state.profile}_${langTag}.bin`;
  }

  async function savePatchedRom(bytes, filename) {
    if (isTauri) {
      const savedPath = await tauriInvoke('save_rom_dialog', { defaultName: filename, bytes: Array.from(bytes) });
      if (!savedPath) return false;
      setStatus(`Studio saved ${savedPath}.`, 'success');
      return true;
    }
    const blob = new Blob([bytes], { type: 'application/octet-stream' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = filename;
    document.body.appendChild(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 4000);
    return true;
  }

  /* ---- UART Modal & Progress Handling ---- */
  const speedSelect = document.getElementById('uart-speed');
  const linkStats = document.getElementById('uart-stats');
  const downloadLinkReport = document.getElementById('save-link-report');
  let linkReport = null;
  downloadLinkReport.addEventListener('click', () => {
    if (!linkReport) return;
    const url = URL.createObjectURL(new Blob([JSON.stringify(linkReport, null, 2)], {type:'application/json'}));
    const link = document.createElement('a');
    link.href = url;
    link.download = 'paradise-eco-serial.json';
    link.click();
    setTimeout(() => URL.revokeObjectURL(url), 4000);
  });
  const chooseAdapter = document.getElementById('choose-adapter');
  const maxBaud = () => Number(speedSelect.value);
  function connectBrowser(port) {
    const startedAt = performance.now();
    return window.ParadiseEcoFlash.connectWebSerial(updateUartProgress, undefined, port, maxBaud(), stats => {
      const duration = performance.now() - startedAt;
      linkReport = {
        schema: 1,
        elapsed_ms: Math.round(duration),
        session_bytes_per_second: Math.round(stats.write_bytes * 1000 / Math.max(duration, 1)),
        ...stats,
      };
      downloadLinkReport.hidden = false;
      linkStats.textContent = `${stats.baud.toLocaleString()} baud · ${stats.completedWrites} sectors verified · ${stats.timeouts} timeouts · ${stats.shortReplies} wrong lengths · ${stats.badCrc} CRC errors · ${stats.rejectedFrames - stats.badCrc} malformed · ${stats.reopens} reopens · ${stats.recoveredReads} recovered`;
    });
  }
  function updateUartProgress(p) {
    if (p.phase === 'speed') { linkStats.textContent = p.message; return; }
    el.uartProgressWrap.hidden = false;
    const pct = p.total > 0 ? Math.min(100, Math.round((p.done / p.total) * 100)) : 0;
    if (p.phase === 'finish') el.uartProgressBar.removeAttribute('value');
    else el.uartProgressBar.value = pct;
    el.uartProgressLabel.textContent = p.message || p.phase;
    el.uartProgressPct.textContent = p.phase === 'finish' ? '' : `${pct}%`;
  }

  async function refreshNativePorts() {
    if (!isTauri) return;
    try {
      const ports = await tauriInvoke('list_uart_ports');
      el.portSelect.innerHTML = '';
      if (!ports.length) {
        const opt = document.createElement('option');
        opt.value = '';
        opt.textContent = 'Connect a USB-UART adapter. Select Refresh.';
        el.portSelect.appendChild(opt);
      } else {
        for (const p of ports) {
          const opt = document.createElement('option');
          opt.value = p.name;
          opt.textContent = `${p.name} · ${p.description}`;
          el.portSelect.appendChild(opt);
        }
      }
    } catch (err) {
      setUartLog(`Failed to scan serial ports: ${err}`, 'error');
    }
  }

  function canFlashInStudio() {
    return Boolean(!state.building && state.romBytes && state.inspection && !state.buildError && !state.inspection.already_patched && state.inspection.wave !== 'MyLab');
  }

  function setUartBusy(busy) {
    state.uartBusy = busy;
    speedSelect.disabled = busy;
    chooseAdapter.disabled = busy;
    if (busy) linkStats.textContent = '';
    el.uartDialog.setAttribute('closedby', busy ? 'none' : 'any');
    for (const button of el.uartDialog.querySelectorAll('form[method="dialog"] button')) {
      button.disabled = busy;
    }
    el.dialogRunDump.disabled = runResume.disabled = busy;
    el.dialogRunPreflight.disabled = busy || !canFlashInStudio();
    el.dialogRunFlash.disabled = busy || !canFlashInStudio() || !hasValidPreflightForCurrentBuild();
    el.btnRefreshPorts.disabled = busy;
    el.portSelect.disabled = busy;
    el.btnDownloadBackup.disabled = busy;
  }

  function openUartDialog(focusFlash, resume = false) {
    if (state.uartBusy) return;
    state.flashDialog = focusFlash;
    linkStats.textContent = '';
    el.dialogRunDump.hidden = focusFlash || resume;
    runResume.hidden = !resume;
    el.dialogRunPreflight.hidden = el.dialogRunFlash.hidden = !focusFlash;
    document.getElementById('flash-options-box').hidden = !focusFlash;
    document.getElementById('wiring-guide').open = !hasValidPreflightForCurrentBuild();
    document.getElementById('connection-next').textContent = focusFlash
      ? 'Select Check device. Studio will prepare the update and show what will change.'
      : 'Select Read 16 MiB to copy the device into Studio. This leaves the device storage unchanged.';
    if (resume) document.getElementById('connection-next').textContent =
      'Connect the same Tama in Download mode. Studio checks the installed bytes and the original recovery copy before resuming.';
    el.uartProgressWrap.hidden = true;
    document.getElementById('uart-dialog-title').textContent = resume ? 'Resume update' : focusFlash ? 'Update your Tama' : 'Connect your Tama';
    setUartLog(state.inspection?.wave === 'MyLab' ? 'Direct MyLab flashing is disabled in Studio.' : '');
    renderPreflightBox();
    el.dialogRunPreflight.disabled = state.uartBusy || !canFlashInStudio();
    el.dialogRunFlash.disabled = state.uartBusy || !canFlashInStudio() || !hasValidPreflightForCurrentBuild();
    if (isTauri) {
      el.nativePortRow.hidden = false;
      refreshNativePorts();
    } else {
      el.nativePortRow.hidden = true;
      if (!window.ParadiseEcoFlash.isSupported()) {
        setUartLog('This browser lacks Web Serial. Use Chrome, Edge or the desktop app.', 'error');
      }
    }
    el.uartDialog.showModal();
    if (resume) runResume.focus();
    if (focusFlash && canFlashInStudio()) {
      (hasValidPreflightForCurrentBuild() ? el.dialogRunFlash : el.dialogRunPreflight).focus();
    }
  }

  async function recordLiveBackup(bytes, edName) {
    const bpSha = await window.ParadiseEcoFlash.sha256Hex(bytes.subarray(0, 0x11000));
    const dpdSha = await window.ParadiseEcoFlash.sha256Hex(bytes.subarray(0x110000, 0x111000));
    const fullSha = await window.ParadiseEcoFlash.sha256Hex(bytes);
    const fp = `${bpSha}:${dpdSha}`;
    const current = state.liveBackups.get(fp);
    if (current?.sha256 === fullSha) return current;
    const stamp = new Date().toISOString().replace(/[:.]/g, '-').slice(0, 19);
    const filename = `Paradise_Recovery_${stamp}_${edName.replace(/[^A-Za-z0-9]+/g, '_')}_${fullSha.slice(0, 12)}.bin`;
    const entry = { bytes, sha256: fullSha, filename, edition_name: edName, unit_fingerprint: fp, recoveryLocation: null };
    state.liveBackups.set(fp, entry);
    return entry;
  }

  async function storeRecoveryCopy(backup) {
    const key = 'backup:' + backup.filename;
    await studioFiles('readwrite', store => store.put({bytes: backup.bytes, sha256: backup.sha256}, key));
    const verified = await studioFiles('readonly', store => store.get(key));
    if (await window.ParadiseEcoFlash.sha256Hex(verified.bytes) !== backup.sha256)
      throw new Error('Recovery copy failed verification.');
    backup.recoveryLocation = 'in Studio';
    refreshRecoveryList().catch(() => {});
  }

  async function runUartDump() {
    if (state.uartBusy) return;
    setUartBusy(true);
    setUartLog('Connecting to Tamagotchi Paradise and negotiating flasher speed...');
    try {
      let romBytes, edName;
      if (isTauri) {
        const port = el.portSelect.value;
        if (!port) throw new Error('Select a USB-UART serial port first.');
        const res = await tauriInvoke('uart_dump_rom', { port, maxBaud: maxBaud() });
        romBytes = new Uint8Array(res.rom);
        edName = res.device.edition_name;
      } else {
        const port = state.selectedSerialPort || await window.ParadiseEcoFlash.requestWebSerialPort();
        state.selectedSerialPort = port;
        let dev;
        try {
          dev = await connectBrowser(port);
        } catch (connErr) {
          state.selectedSerialPort = null;
          throw connErr;
        }
        try {
          edName = dev.info.edition_name;
          romBytes = await dev.dump(updateUartProgress, undefined);
        } finally {
          await dev.close();
        }
      }
      const bk = await recordLiveBackup(romBytes, edName);
      let savedLocally = true;
      try {
        await storeRecoveryCopy(bk);
      } catch {
        savedLocally = false;
        await savePatchedRom(bk.bytes, bk.filename);
      }
      await loadRomBytes(romBytes, bk.filename);
      if (!savedLocally) setStatus('Studio could not store the read locally. Check that you saved the downloaded copy.', 'warning');
      if (el.uartDialog.open) el.uartDialog.close('dumped');
    } catch (err) {
      setUartLog(`Studio could not read the device. ${err.message || err}`, 'error');
    } finally {
      setUartBusy(false);
    }
  }

  async function runUartPreflight() {
    if (state.uartBusy || !canFlashInStudio()) return;
    if (!resumeUpdate.hidden) {
      setUartLog('Resume the interrupted update from the firmware panel before checking a new update.', 'warning');
      return;
    }
    setUartBusy(true);
    try {
      // Call the chooser while the click still grants permission to open it.
      const browserPort = isTauri ? null : state.selectedSerialPort || await window.ParadiseEcoFlash.requestWebSerialPort();
      if (!isTauri) state.selectedSerialPort = browserPort;
      if (!hasValidBuiltArtifact()) {
        setUartLog('Studio is building the firmware.');
        await runPatchBuild();
      }
      if (!hasValidBuiltArtifact()) throw new Error('Studio could not build this firmware. Check the build error and try again.');
      const artifact = state.builtArtifact;
      state.preflightPlan = null;
      renderPreflightBox();
      let plan;
      let capturedBackupBytes = null;
      if (isTauri) {
        const port = el.portSelect.value;
        if (!port) throw new Error('Select a USB-UART serial port first.');
        setUartLog('Studio is checking protected regions and copying the device.');
        const res = await tauriInvoke('uart_preflight_rom', {
          port, maxBaud: maxBaud(),
          rom: Array.from(artifact.patchedBytes),
          opts: {
            only_changed: true,
            keep_saves: true,
            verify_after: true,
            expected_image_sha256: artifact.outputSha256,
          },
        });
        plan = res.plan;
        if (res.backup_bytes) capturedBackupBytes = new Uint8Array(res.backup_bytes);
      } else {
        setUartLog('Checking the connected Tama…');
        let dev;
        try {
          dev = await connectBrowser(browserPort);
        } catch (connErr) {
          state.selectedSerialPort = null;
          throw connErr;
        }
        try {
          const existingBk = state.romUnitFingerprint ? state.liveBackups.get(state.romUnitFingerprint) : null;
          plan = await dev.preflight(artifact.patchedBytes, {
            source: state.romBytes,
            knownBackup: existingBk?.bytes || state.romBytes,
            studio: true,
            only_changed: true,
            keep_saves: true,
          }, updateUartProgress, undefined);
          capturedBackupBytes = plan.backup_bytes || null;
        } finally {
          await dev.close();
        }
      }

      const backup = capturedBackupBytes
        ? await recordLiveBackup(capturedBackupBytes, plan.device.edition_name)
        : currentUnitBackup();
      if (!backup || backup.sha256 !== plan.backup_sha256) {
        throw new Error('The device snapshot did not match its check. Check the device again.');
      }
      state.preflightPlan = plan;
      document.getElementById('wiring-guide').open = false;
      document.getElementById('connection-next').textContent = '';
      if (!backup.recoveryLocation) {
        try {
          await storeRecoveryCopy(backup);
        } catch {
          setUartLog('Studio could not store the recovery copy here. Use Save recovery copy to continue.', 'warning');
          renderPreflightBox();
          return;
        }
      }
      renderPreflightBox();
      setUartLog(plan.sectors_to_write
        ? 'Ready to install. The update keeps your current progress.'
        : 'Choose Finish on Tama to leave the flash tool without writing.', 'success');
    } catch (err) {
      state.preflightPlan = null;
      renderPreflightBox();
      setUartLog(`Studio stopped before writing. ${err.message || err}`, 'error');
    } finally {
      el.uartProgressWrap.hidden = true;
      setUartBusy(false);
      if (!el.dialogRunFlash.disabled) el.dialogRunFlash.focus();
    }
  }

  async function openBrowserDevice(port) {
    state.selectedSerialPort = port;
    try {
      return await connectBrowser(port);
    } catch (error) {
      state.selectedSerialPort = null;
      throw error;
    }
  }

  async function flashBrowserDevice(dev, candidate, plan, snapshot, journal, resume) {
    const checkpoint = journal ? async next => {
      await studioFiles('readwrite', store => store.put({...journal, checkpoint: next}, journalKey));
    } : undefined;
    try {
      const report = await dev.flash(candidate, {plan, snapshot, checkpoint, resume: resume ? journal.checkpoint : null},
        updateUartProgress);
      if (journal && report.finalization === 'acknowledged') {
        await studioFiles('readwrite', store => store.delete(journalKey));
        resumeUpdate.hidden = true;
      }
      return report;
    } catch (error) {
      // If the flash operation stopped before the first sector was attempted,
      // there is no interrupted image. Keep the full recovery copy regardless.
      if (journal && !resume) {
        const live = await refreshJournal();
        if (live?.checkpoint.verified === 0 && live.checkpoint.pending === null) {
          await studioFiles('readwrite', store => store.delete(journalKey));
          resumeUpdate.hidden = true;
        }
      }
      throw error;
    }
  }

  function showFlashResult(report) {
    const secs = (report.elapsed_ms / 1000).toFixed(1);
    const summary = report.sectors_written
      ? `Studio verified ${report.sectors_written} written sectors on ${report.device.edition_name} in ${secs} seconds at ${Number(report.device.baud_rate).toLocaleString()} baud. Your current save matched byte for byte. `
      : 'Your Tama already matches this update. Your current save matched. ';
    const finished = report.finalization === 'acknowledged';
    const detail = report.finalization === 'rejected' ? 'The device rejected the finish command.' : 'Studio could not confirm the finish command.';
    const result = summary + (finished
      ? 'Hold C to leave the flash tool. Choose CONTINUE to check your save.'
      : `${detail} Keep your Tama powered on and retain the verified backup. Studio confirmed the flash bytes.`);
    setUartLog(result, finished ? 'success' : 'warning');
    setStatus(result, finished ? 'success' : 'warning');
  }

  async function resumeBrowserUpdate() {
    if (state.uartBusy || isTauri) return;
    setUartBusy(true);
    setUartLog('Checking the original copy and the interrupted update…');
    try {
      const port = state.selectedSerialPort || await window.ParadiseEcoFlash.requestWebSerialPort();
      const report = await withBrowserFlashLock(async () => {
        const journal = await refreshJournal();
        if (journal?.version !== 1) throw new Error('Studio could not load the update journal.');
        const backup = await studioFiles('readonly', store => store.get(journal.backupKey));
        if (!backup || backup.sha256 !== journal.plan.backup_sha256) throw new Error('The original recovery copy is missing.');
        const dev = await openBrowserDevice(port);
        try {
          return await flashBrowserDevice(dev, journal.candidate, journal.plan, backup.bytes, journal, true);
        } finally {
          await dev.close();
        }
      });
      showFlashResult(report);
      runResume.hidden = resumeUpdate.hidden;
    } catch (error) {
      setUartLog(`Studio stopped while resuming. ${error.message || error} Keep your Tama powered on.`, 'error');
    } finally {
      el.uartProgressWrap.hidden = true;
      setUartBusy(false);
    }
  }

  async function runUartFlash() {
    if (state.uartBusy || !canFlashInStudio()) return;
    if (!hasValidPreflightForCurrentBuild()) {
      setUartLog('Choose Check device to prepare a fresh update.', 'error');
      return;
    }
    setUartBusy(true);
    try {
      const artifact = state.builtArtifact;
      const plan = state.preflightPlan;
      const backup = state.liveBackups.get(plan.unit_fingerprint);
      if (!backup || !backup.recoveryLocation) {
        throw new Error('Save the current recovery copy before installing.');
      }

      setUartLog('Checking the live device before installation…');
      let report;
      if (isTauri) {
        const port = el.portSelect.value;
        if (!port) throw new Error('Select a USB-UART serial port first.');
        report = await tauriInvoke('uart_flash_rom', {
          port, maxBaud: maxBaud(),
          rom: Array.from(artifact.patchedBytes),
          opts: {
            only_changed: plan.only_changed,
            keep_saves: true,
            verify_after: true,
            expected_image_sha256: artifact.outputSha256,
            existing_backup_fingerprint: plan.unit_fingerprint,
            existing_backup_sha256: backup.sha256,
          },
        });
      } else {
        const port = state.selectedSerialPort || await window.ParadiseEcoFlash.requestWebSerialPort();
        report = await withBrowserFlashLock(async () => {
          const pending = await refreshJournal().catch(() => null);
          if (pending) throw new Error('Resume the interrupted update from the firmware panel first.');
          const dev = await openBrowserDevice(port);
          try {
            let journal = null;
            if (plan.order.length && backup.recoveryLocation === 'in Studio') {
              const {backup_bytes, target_rom, ...savedPlan} = plan;
              journal = {
                version: 1,
                plan: savedPlan,
                candidate: artifact.patchedBytes,
                backupKey: 'backup:' + backup.filename,
                checkpoint: {verified: 0, pending: null},
              };
              await studioFiles('readwrite', store => store.add(journal, journalKey));
              resumeUpdate.hidden = false;
            }
            return await flashBrowserDevice(dev, artifact.patchedBytes, plan, backup.bytes, journal, false);
          } finally {
            await dev.close();
          }
        });
      }
      showFlashResult(report);
      // Invalidate old preflight plan after write completes so any future write re-preflights live flash
      state.preflightPlan = null;
      renderPreflightBox();
    } catch (err) {
      // Never auto-power-cycle or auto-retry; retain pre-flash backup for recovery
      state.preflightPlan = null;
      renderPreflightBox();
      setUartLog(
        `Studio stopped writing. ${err.message || err} Keep your Tama powered on. Do not retry or reset before checking the failure. Studio retained your backup.`,
        'error'
      );
    } finally {
      el.uartProgressWrap.hidden = true;
      setUartBusy(false);
    }
  }

  /* ---- Event Wiring ---- */
  function bindEvents() {
    window.addEventListener('beforeunload', (event) => {
      if (state.uartBusy) {
        event.preventDefault();
        event.returnValue = true;
      }
    });
    // Runtime badge
    el.runtimeBadge.textContent = 'Connection help';

    // Listen to native Tauri UART progress events if available
    if (isTauri && window.__TAURI_INTERNALS__?.transformCallback) {
      // Tauri v2 event listener bridge (gracefully optional)
      window.addEventListener('paradise-uart-progress', (ev) => updateUartProgress(ev.detail));
    }

    // Drag-and-drop & click file loading
    el.dropzone.addEventListener('click', () => el.fileInput.click());
    el.dropzone.addEventListener('keydown', (e) => {
      if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); el.fileInput.click(); }
    });
    el.fileInput.addEventListener('change', async () => {
      const file = el.fileInput.files?.[0];
      if (!file) return;
      el.fileInput.value = '';
      await loadRomBytes(() => file.arrayBuffer(), file.name);
    });
    for (const ev of ['dragenter', 'dragover']) {
      el.dropzone.addEventListener(ev, (e) => { e.preventDefault(); el.dropzone.classList.add('dragover'); });
    }
    for (const ev of ['dragleave', 'drop']) {
      el.dropzone.addEventListener(ev, (e) => { e.preventDefault(); el.dropzone.classList.remove('dragover'); });
    }
    el.dropzone.addEventListener('drop', async (e) => {
      const file = e.dataTransfer?.files?.[0];
      if (!file) return;
      await loadRomBytes(() => file.arrayBuffer(), file.name);
    });

    maxButton.addEventListener('click', () => {
      state.profile = 'safe_max_v3';
      state.powerCore = el.optPower.checked = true;
      state.fineUiEco = el.optFineUi.checked = true;
      state.compactArc2 = el.optCompact.checked = false;
      state.wave3Lz4All = el.optWave3Lz4.checked = false;
      state.deflateSprites = el.optDeflateSprites.checked = false;
      state.lossyPreset = 'off';
      state.pruneFonts = el.optPruneFonts.checked = false;
      state.keepLangs = new Set(ALL_LANGS);
      for (const key of maxFlags) state[key] = true;
      document.querySelectorAll('[data-preset]').forEach(b => b.classList.remove('active'));
      syncLangChips();
      invalidateBuildAndPreflight();
      refreshUI();

    });

    // Presets
    document.querySelectorAll('[data-preset]').forEach((btn) => {
      btn.addEventListener('click', () => {
        const p = btn.dataset.preset;
        state.profile = p;
        document.querySelectorAll('[data-preset]').forEach((b) => b.classList.toggle('active', b === btn));
        if (p === 'safe_max_v3') {
          state.powerCore = true; state.fineUiEco = true; state.compactArc2 = true; state.pruneFonts = false;
        } else if (p === 'stock_visuals') {
          state.lossyPreset = 'off';
          state.wave3Lz4All = false;
          state.powerCore = true; state.fineUiEco = false; state.compactArc2 = true; state.pruneFonts = false;
          clearMenuBackedQol();
        } else {
          state.powerCore = false; state.fineUiEco = false; state.compactArc2 = true; state.pruneFonts = false;
          clearMenuBackedQol();
        }
        el.optPower.checked = state.powerCore;
        el.optFineUi.checked = state.fineUiEco;
        el.optCompact.checked = state.compactArc2;
        el.optWave3Lz4.checked = state.wave3Lz4All;
        el.optPruneFonts.checked = state.pruneFonts;
        invalidateBuildAndPreflight();
        refreshUI();
      });
    });

    // Switch toggles
    el.optPower.addEventListener('change', () => {
      state.powerCore = el.optPower.checked;
      if (!state.powerCore) {
        state.fineUiEco = el.optFineUi.checked = false;
        clearMenuBackedQol();
        state.profile = 'space_compactor';
      }
      else if (state.powerCore && state.fineUiEco) state.profile = 'safe_max_v3';
      else if (state.powerCore) state.profile = 'stock_visuals';
      invalidateBuildAndPreflight();
      refreshUI();
    });
    el.optFineUi.addEventListener('change', () => {
      state.fineUiEco = el.optFineUi.checked;
      if (state.fineUiEco) {
        state.profile = 'safe_max_v3';
      } else {
        clearMenuBackedQol();
        if (state.powerCore) state.profile = 'stock_visuals';
      }
      invalidateBuildAndPreflight();
      refreshUI();
    });
    el.optCompact.addEventListener('change', () => { state.compactArc2 = el.optCompact.checked; invalidateBuildAndPreflight(); refreshUI(); });
    el.optWave3Lz4.addEventListener('change', () => { state.wave3Lz4All = el.optWave3Lz4.checked; invalidateBuildAndPreflight(); refreshUI(); });
    if (el.optDeflateSprites) {
      document.getElementById('opt-deflate-all').onchange = () => { invalidateBuildAndPreflight(); refreshUI(); };
      el.optDeflateSprites.addEventListener('change', () => { state.deflateSprites = el.optDeflateSprites.checked; invalidateBuildAndPreflight(); refreshUI(); });
    }
    for (const input of suiteInputs) {
      input.addEventListener('change', () => {
        if (input.checked) ensureFineUiForQol();
        invalidateBuildAndPreflight();
        refreshUI();
      });
    }
    for (const input of document.querySelectorAll('[data-bank]')) {
      const key = input.dataset.bank;
      const remove = document.getElementById('remove-'+key);
      remove.onclick = () => {
        input.value = '';
        delete banks[key];
        bankRevision++;
        remove.hidden = true;
        invalidateBuildAndPreflight();
        refreshUI();
      };
      input.onchange = async () => {
        const file = input.files[0];
        if (!file) { remove.click(); return; }
        try {
          if (file.size > 0x60000) throw Error('File exceeds program storage.');
          const data = new Uint8Array(await file.arrayBuffer());
          if (file !== input.files[0]) return;
          window.ParadiseEcoEngine.validateProgramBank(key,data);
          banks[key] = data;
          bankRevision++;
          remove.hidden = false;
          invalidateBuildAndPreflight();
          refreshUI();
        } catch (e) { remove.click(); setStatus(e.message,'error'); }
      };
    }
    if (el.optAppTotp) {
      el.optAppTotp.addEventListener('change', () => {
        state.appTotp = el.optAppTotp.checked;
        if (state.appTotp) ensureFineUiForQol();
        invalidateBuildAndPreflight();
        refreshUI();
      });
    }
    if (el.optAppPico8) {
      el.optAppPico8.addEventListener('change', () => {
        state.appPico8 = el.optAppPico8.checked;
        if (state.appPico8) ensureFineUiForQol();
        invalidateBuildAndPreflight();
        refreshUI();
      });
    }
    if (el.p8Dropzone && el.p8FileInput) {
      for (const [name, data] of Object.entries(window.ParadiseSamples || {})) {
        const sample = document.createElement('button');
        sample.type = 'button';
        sample.className = 'mini-chip';
        sample.textContent = name.startsWith('Orbit') ? 'Orbit' : 'Button check';
        sample.onclick = () => addP8CartFiles([new File([Uint8Array.from(atob(data), ch => ch.charCodeAt(0))], name)]);
        document.getElementById('p8-samples').append(sample);
      }
      el.p8Dropzone.addEventListener('click', e => { if (e.target !== el.p8FileInput) el.p8FileInput.click(); });
      el.p8Dropzone.addEventListener('keydown', (e) => {
        if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); el.p8FileInput.click(); }
      });
      el.p8FileInput.addEventListener('change', async () => {
        const files = Array.from(el.p8FileInput.files || []);
        el.p8FileInput.value = '';
        if (files.length) await addP8CartFiles(files);
      });
      for (const ev of ['dragenter', 'dragover']) {
        el.p8Dropzone.addEventListener(ev, (e) => { e.preventDefault(); el.p8Dropzone.classList.add('dragover'); });
      }
      for (const ev of ['dragleave', 'drop']) {
        el.p8Dropzone.addEventListener(ev, (e) => { e.preventDefault(); el.p8Dropzone.classList.remove('dragover'); });
      }
      el.p8Dropzone.addEventListener('drop', async (e) => {
        const files = Array.from(e.dataTransfer?.files || []);
        if (files.length) await addP8CartFiles(files);
      });
    }
    if (el.lossySeg) {
      el.lossySeg.querySelectorAll('[data-lossy]').forEach((btn) => {
        btn.addEventListener('click', () => {
          if (!state.compactArc2) return;
          state.lossyPreset = btn.dataset.lossy;
          invalidateBuildAndPreflight();
          refreshUI();
        });
      });
    }
    el.optPruneFonts.addEventListener('change', () => { state.pruneFonts = el.optPruneFonts.checked; invalidateBuildAndPreflight(); refreshUI(); });

    // Quality of Life presets & individual toggles
    el.btnQolBalanced.addEventListener('click', () => {
      state.qolWakeFix = true;
      state.qolAutoSitter = true;
      state.qolDayPass = true;
      state.qolWakeShift = true;
      state.qolNoPenalty = false;
      state.qolAlertVolume = true;
      state.qolTelemetryHud = true;
      state.qolTravelFreeze = true;
      ensureFineUiForQol();
      invalidateBuildAndPreflight();
      refreshUI();
    });
    el.btnQolOff.addEventListener('click', () => {
      state.qolWakeFix = false;
      state.qolAutoSitter = false;
      state.qolDayPass = false;
      state.qolWakeShift = false;
      state.qolNoPenalty = false;
      state.qolAlertVolume = false;
      state.qolTelemetryHud = false;
      state.qolTravelFreeze = false;
      invalidateBuildAndPreflight();
      refreshUI();
    });
    el.optQolWakeFix.addEventListener('change', () => { state.qolWakeFix = el.optQolWakeFix.checked; invalidateBuildAndPreflight(); refreshUI(); });
    el.optQolAutoSitter.addEventListener('change', () => {
      state.qolAutoSitter = el.optQolAutoSitter.checked;
      if (state.qolAutoSitter) {
        state.qolWakeFix = true;
        ensureFineUiForQol();
      }
      invalidateBuildAndPreflight();
      refreshUI();
    });
    el.optQolDayPass.addEventListener('change', () => { state.qolDayPass = el.optQolDayPass.checked; invalidateBuildAndPreflight(); refreshUI(); });
    el.optQolWakeShift.addEventListener('change', () => {
      state.qolWakeShift = el.optQolWakeShift.checked;
      if (state.qolWakeShift) ensureFineUiForQol();
      invalidateBuildAndPreflight();
      refreshUI();
    });
    el.optQolNoPenalty.addEventListener('change', () => { state.qolNoPenalty = el.optQolNoPenalty.checked; invalidateBuildAndPreflight(); refreshUI(); });
    el.optQolAlertVolume.addEventListener('change', () => {
      state.qolAlertVolume = el.optQolAlertVolume.checked;
      if (state.qolAlertVolume) ensureFineUiForQol();
      invalidateBuildAndPreflight();
      refreshUI();
    });
    el.optQolTelemetryHud.addEventListener('change', () => {
      state.qolTelemetryHud = el.optQolTelemetryHud.checked;
      if (state.qolTelemetryHud) ensureFineUiForQol();
      invalidateBuildAndPreflight();
      refreshUI();
    });
    el.optQolTravelFreeze.addEventListener('change', () => {
      state.qolTravelFreeze = el.optQolTravelFreeze.checked;
      if (state.qolTravelFreeze) ensureFineUiForQol();
      invalidateBuildAndPreflight();
      refreshUI();
    });

    // Language pills
    el.langGrid.querySelectorAll('.lang-chip').forEach((chip) => {
      chip.addEventListener('click', () => {
        const code = chip.dataset.lang;
        if (state.keepLangs.has(code)) {
          if (state.keepLangs.size === 1) {
            setStatus('At least 1 language must stay enabled so menus remain readable.', 'error');
            return;
          }
          state.keepLangs.delete(code);
        } else {
          state.keepLangs.add(code);
        }
        syncLangChips();
        invalidateBuildAndPreflight();
        refreshUI();
      });
    });

    el.btnLangToggleAll.addEventListener('click', () => {
      const allSelected = state.keepLangs.size === ALL_LANGS.length;
      state.keepLangs = new Set(allSelected ? ['EN'] : ALL_LANGS);
      syncLangChips();
      invalidateBuildAndPreflight();
      refreshUI();
    });

    chooseAdapter.hidden = isTauri || !window.ParadiseEcoFlash.isSupported();
    chooseAdapter.onclick = async () => {
      if (state.uartBusy) return;
      setUartBusy(true);
      try {
        state.selectedSerialPort = await window.ParadiseEcoFlash.requestWebSerialPort();
        window.ParadiseEcoFlash.resetSessionBaud();
        state.preflightPlan = null;
        setUartLog('Adapter selected. Check the connected device.');
      } catch (error) {
        if (error.name !== 'NotFoundError') setUartLog(error.message, 'error');
      } finally {
        renderPreflightBox();
        setUartBusy(false);
      }
    };

    speedSelect.addEventListener('change', () => {
      window.ParadiseEcoFlash?.resetSessionBaud?.();
      linkStats.textContent = '';
      state.preflightPlan = null;
      renderPreflightBox();
      el.dialogRunFlash.disabled = true;
    });

    // Clear stale Web Serial port & preflight plan on physical USB disconnect
    if (navigator.serial && typeof navigator.serial.addEventListener === 'function') {
      navigator.serial.addEventListener('disconnect', (ev) => {
        if (!state.selectedSerialPort || ev.target === state.selectedSerialPort) {
          state.selectedSerialPort = null;
          window.ParadiseEcoFlash?.resetSessionBaud?.();
          if (!state.uartBusy) {
            state.preflightPlan = null;
            renderPreflightBox();
            el.dialogRunFlash.disabled = state.uartBusy || !canFlashInStudio() || !hasValidPreflightForCurrentBuild();
          }
        }
      });
    }

    el.portSelect.addEventListener('change', () => {
      state.preflightPlan = null;
      renderPreflightBox();
      el.dialogRunFlash.disabled = state.uartBusy || !canFlashInStudio() || !hasValidPreflightForCurrentBuild();
    });

    el.btnDownloadBackup.addEventListener('click', async () => {
      const backup = currentUnitBackup();
      if (!backup || state.uartBusy) return;
      setUartBusy(true);
      try {
        if (backup.recoveryLocation || isTauri) {
          const saved = await savePatchedRom(backup.bytes, backup.filename);
          if (saved && isTauri) backup.recoveryLocation = 'to your computer';
        } else if ('showSaveFilePicker' in window) {
          const handle = await window.showSaveFilePicker({suggestedName: backup.filename});
          const writer = await handle.createWritable();
          await writer.write(backup.bytes);
          await writer.close();
          const saved = await handle.getFile();
          if (await window.ParadiseEcoFlash.sha256Hex(new Uint8Array(await saved.arrayBuffer())) !== backup.sha256)
            throw new Error('The saved recovery file did not match.');
          backup.recoveryLocation = 'to your computer';
        } else {
          throw new Error('Storage is unavailable here. Open Studio in a regular Chrome or Edge window, or use the desktop app.');
        }
        if (backup.recoveryLocation && state.preflightPlan) setUartLog('Recovery copy saved. Ready to install.', 'success');
      } catch (error) {
        if (error.name !== 'AbortError') setUartLog(error.message, 'error');
      } finally {
        renderPreflightBox();
        setUartBusy(false);
      }
    });

    // Main CTA buttons
    el.btnBuild.addEventListener('click', async () => {
      try {
        const { patchedBytes } = await runPatchBuild();
        if (!await savePatchedRom(patchedBytes, suggestedOutputName())) setStatus('You canceled the save.');
      } catch (err) {
        setStatus(`Studio could not build the file. ${err.message || err}`, 'error');
      }
    });
    el.btnDump.addEventListener('click', () => openUartDialog(false));
    el.openWiringBtn.addEventListener('click', () => openUartDialog(false));
    el.btnFlash.addEventListener('click', () => openUartDialog(true));
    el.btnRefreshPorts.addEventListener('click', refreshNativePorts);
    el.dialogRunDump.addEventListener('click', runUartDump);
    el.dialogRunPreflight.addEventListener('click', runUartPreflight);
    el.dialogRunFlash.addEventListener('click', runUartFlash);
    resumeUpdate.addEventListener('click', () => openUartDialog(false, true));
    runResume.addEventListener('click', resumeBrowserUpdate);

    // Native <dialog> clean close value reset + Safari closedby="any" fallback
    el.uartDialog.addEventListener('close', () => {
      el.uartDialog.returnValue = '';
    });
    el.uartDialog.addEventListener('cancel', (e) => {
      if (state.uartBusy) e.preventDefault();
    });
    el.uartDialog.addEventListener('submit', (e) => {
      if (state.uartBusy) e.preventDefault();
    });
    if (!('closedBy' in HTMLDialogElement.prototype)) {
      const outside = (e) => {
        const r = el.uartDialog.getBoundingClientRect();
        return e.clientX < r.left || e.clientX > r.right || e.clientY < r.top || e.clientY > r.bottom;
      };
      let pressedOut = false;
      el.uartDialog.addEventListener('pointerdown', (e) => { pressedOut = outside(e); });
      el.uartDialog.addEventListener('pointerup', (e) => { if (!state.uartBusy && pressedOut && outside(e)) el.uartDialog.close(); });
    }
  }

  /* ---- Native Programs Helpers (2FA Vault & PICO-8 Carts) ---- */
  function showP8Error(msg) {
    if (!el.p8Err) return;
    el.p8Err.textContent = msg;
    el.p8Err.hidden = !msg;
  }

  const controlPresets = {
    Platform: [1, 2, 3, 5, 6, 0, 6],
    'D-pad': [1, 2, 4, 3, 5, 0, 6],
    'Six buttons': [1, 2, 3, 5, 6, 4, 4],
    'Swap O / X': [1, 2, 3, 6, 5, 0, 6],
  };
  const actions = ['Off', 'Left', 'Right', 'Up', 'Down', 'O', 'X'];
  const inputs = ['Dial left', 'Dial right', 'Button A', 'Button B', 'Dial click', 'A + B'];
  function cartControls(c) {
    const panel = document.createElement('div');
    panel.className = 'cart-controls';
    const heading = document.createElement('h3');
    const toolbar = document.createElement('div');
    toolbar.className = 'cart-presets';
    const grid = document.createElement('div');
    grid.className = 'cart-grid';
    const help = document.createElement('p');
    help.className = 'prog-hint';
    help.textContent = 'C always pauses. A + B can replace both buttons with one action. Dial hold sets how long each turn stays pressed.';
    const warning = document.createElement('p');
    warning.className = 'cart-warning';
    warning.setAttribute('role', 'status');
    const fields = [...inputs, 'Dial hold'].map((name, i) => {
      const label = document.createElement('label');
      const select = document.createElement('select');
      select.setAttribute('aria-label', c.title + ' · ' + name);
      if (i === 6) {
        for (let n = 1; n <= 12; n++) select.add(new Option(n + (n === 1 ? ' frame' : ' frames'), n));
      } else {
        actions.forEach((a, n) => select.add(new Option(i === 5 && n === 0 ? 'Both actions' : a, n)));
      }
      select.onchange = () => { c.controls[i] = Number(select.value); sync(true); };
      label.append(name, select);
      grid.append(label);
      return select;
    });
    for (const [name, values] of Object.entries(controlPresets)) {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'mini-chip';
      btn.textContent = name;
      btn.onclick = () => { c.controls = [...values]; sync(true); };
      toolbar.append(btn);
    }
    function sync(changed) {
      fields.forEach((select, i) => { select.value = c.controls[i]; });
      let selected = 'Custom';
      for (const btn of toolbar.children) {
        const match = controlPresets[btn.textContent].every((v, i) => v === c.controls[i]);
        btn.setAttribute('aria-pressed', String(match));
        if (match) selected = btn.textContent;
      }
      heading.textContent = 'Controls · ' + selected;
      const missing = c.used.filter(n => !c.controls.slice(0, 6).includes(n));
      warning.hidden = !missing.length;
      warning.textContent = 'Assign controls for ' + missing.map(n => actions[n]).join(', ');
      if (changed) { invalidateBuildAndPreflight(); refreshUI(); }
    }
    panel.append(heading, toolbar, grid, help, warning);
    sync(false);
    return panel;
  }

  function bankSize() {
    return window.ParadiseP8.planP8Bank(state.p8Carts.map(c => c.compiledLen)).bytes;
  }

  function renderP8Budget(available = null) {
    if (!el.p8BudgetLabel || !el.p8BudgetBar) return;
    const size = bankSize();
    const over = available !== null && size > available;
    el.p8BudgetBar.hidden = available === null;
    el.p8BudgetBar.max = Math.max(1, available || 0);
    el.p8BudgetBar.value = size;
    el.p8BudgetLabel.classList.toggle('cart-warning', over);
    el.p8BudgetLabel.textContent = state.p8Carts.length + '/16 carts · ' + fmtSizeCompact(size) +
      (available === null ? '. Open a file to check space.' : ' of ' + fmtSizeCompact(available) + (over ? '. Remove a cartridge to fit.' : ' available'));
    return over;
  }

  function drawP8Thumb(canvas, gfx) {
    const ctx = canvas.getContext('2d');
    if (!ctx || !gfx || gfx.length < 8192) return;
    const pal = window.ParadiseP8?.P8_PALETTE_RGB;
    if (!pal) return;
    // Scan first 32 sprites for a non-blank 8x8 icon, or render top-left 32x32 tile block
    let bestSpr = -1;
    for (let s = 1; s < 32; s++) {
      const sx = (s & 15) * 8, sy = (s >> 4) * 8;
      let nonZero = 0;
      for (let y = 0; y < 8; y++) {
        for (let x = 0; x < 8; x++) {
          const b = gfx[(sy + y) * 64 + ((sx + x) >> 1)];
          const c = (x & 1) ? (b >> 4) : (b & 15);
          if (c !== 0) nonZero++;
        }
      }
      if (nonZero >= 10) { bestSpr = s; break; }
    }
    const img = ctx.createImageData(32, 32);
    for (let py = 0; py < 32; py++) {
      for (let px = 0; px < 32; px++) {
        let sx, sy;
        if (bestSpr >= 0) {
          sx = (bestSpr & 15) * 8 + (px >> 2);
          sy = (bestSpr >> 4) * 8 + (py >> 2);
        } else {
          sx = px; sy = py;
        }
        const b = gfx[sy * 64 + (sx >> 1)];
        const c = (sx & 1) ? (b >> 4) : (b & 15);
        const rgb = pal[c] || [0, 0, 0];
        const o = (py * 32 + px) * 4;
        img.data[o] = rgb[0]; img.data[o + 1] = rgb[1]; img.data[o + 2] = rgb[2]; img.data[o + 3] = 255;
      }
    }
    ctx.putImageData(img, 0, 0);
  }

  function renderP8Carts() {
    if (!el.p8CartList) return;
    const picker = document.getElementById('active-cart');
    const index = Math.min(Math.max(state.cartIndex || 0, 0), state.p8Carts.length - 1);
    state.cartIndex = index;
    document.getElementById('cart-picker').hidden = state.p8Carts.length < 2;
    picker.innerHTML = '';
    picker.onchange = () => {
      state.cartIndex = Number(picker.value);
      Array.from(el.p8CartList.children).forEach((li, i) => { li.hidden = i !== state.cartIndex; });
    };
    el.p8CartList.innerHTML = '';
    state.p8Carts.forEach((c, idx) => {
      const li = document.createElement('li');
      li.className = 'p8-cart-item';
      li.hidden = idx !== index;
      picker.add(new Option(`${idx + 1}. ${c.title}`, idx, false, idx === index));
      const cv = document.createElement('canvas');
      cv.className = 'p8-thumb';
      cv.width = 32; cv.height = 32;
      if (c.cover) {
        const { width, height, rgba } = c.cover;
        const src = document.createElement('canvas');
        src.width = width;
        src.height = height;
        src.getContext('2d').putImageData(new ImageData(new Uint8ClampedArray(rgba), width, height), 0, 0);
        cv.getContext('2d').drawImage(src, 0, 0, width, Math.min(width, height), 0, 0, 32, 32);
      } else if (c.gfx.some(Boolean)) {
        drawP8Thumb(cv, c.gfx);
      } else {
        const ctx = cv.getContext('2d');
        ctx.fillStyle = '#272044';
        ctx.fillRect(0, 0, 32, 32);
        ctx.fillStyle = '#ffed64';
        ctx.fillText('LUA', 6, 20);
      }

      const meta = document.createElement('div');
      meta.className = 'p8-cart-meta';
      const title = document.createElement('span');
      title.className = 'p8-cart-title';
      title.textContent = c.title;
      const sub = document.createElement('span');
      sub.className = 'p8-cart-sub';
      sub.textContent = c.name + ' · ' + fmtSizeCompact(c.compiledLen) + ' compiled';
      meta.append(title, sub);
      if (c.usesAudio) {
        const audio = document.createElement('span');
        audio.className = 'p8-cart-sub';
        audio.textContent = 'Tama plays this cartridge without its sound.';
        meta.append(audio);
      }

      const rm = document.createElement('button');
      rm.type = 'button';
      rm.className = 'mini-chip';
      rm.textContent = 'Remove';
      rm.setAttribute('aria-label', `Remove ${c.title}`);
      rm.addEventListener('click', () => {
        state.p8Carts.splice(idx, 1);
        renderP8Carts();
        renderP8Budget();
        invalidateBuildAndPreflight();
        refreshUI();
      });
      const row = document.createElement('div');
      row.className = 'cart-head';
      row.append(cv, meta, rm);
      li.append(row, cartControls(c));
      el.p8CartList.appendChild(li);
    });
    renderP8Budget();
  }

  async function addP8CartFiles(files) {
    showP8Error('');
    const P8 = window.ParadiseP8;
    if (!P8) { showP8Error('PICO-8 compiler module not loaded.'); return; }
    const firstNewCart = state.p8Carts.length;
    for (const file of files) {
      if (state.p8Carts.length >= P8.P8_MAX_CARTS) {
        showP8Error(`Maximum ${P8.P8_MAX_CARTS} PICO-8 cartridges reached.`);
        break;
      }
      try {
        const rawBytes = new Uint8Array(await file.arrayBuffer());
        const parsed = P8.parseP8Cart(rawBytes, file.name);
        const controls = [...controlPresets[file.name === 'Buttons.p8' ? 'Six buttons' : 'Platform']];
        const compiled = P8.compileP8Cart(parsed, controls);
        const used = file.name === 'Buttons.p8' ? [1,2,3,4,5,6] : [...new Set(Array.from(parsed.luaSrc.matchAll(/\bbtnp?\s*\(\s*([0-5])\s*[,)]/g), m => Number(m[1]) + 1))];
        state.p8Carts.push({
          name: file.name, controls, used,
          title: compiled.title,
          rawBytes,
          compiledLen: compiled.bytes.length,
          usesAudio: compiled.usesAudio,
          gfx: compiled.gfx,
          cover: parsed.cover,
          funcCount: compiled.funcCount,
          codeLen: compiled.codeLen,
        });
      } catch (err) {
        showP8Error(`Could not compile ${file.name}: ${err.message || err}`);
      }
    }
    if (state.p8Carts.length > firstNewCart) state.cartIndex = firstNewCart;
    renderP8Carts();
    invalidateBuildAndPreflight();
    refreshUI();
  }

  function syncLangChips() {
    el.langGrid.querySelectorAll('.lang-chip').forEach((chip) => {
      const keep = state.keepLangs.has(chip.dataset.lang);
      chip.classList.toggle('keep', keep);
      chip.setAttribute('aria-pressed', String(keep));
    });
    const allSelected = state.keepLangs.size === ALL_LANGS.length;
    el.btnLangToggleAll.textContent = allSelected ? 'Keep English only' : 'Select all';
    el.btnLangToggleAll.classList.toggle('active', allSelected);
    el.btnLangToggleAll.setAttribute('aria-pressed', String(allSelected));
  }

  bindEvents();
  syncLangChips();
  refreshUI();
  studioFiles('readonly', store => store.get('original')).then(async entry => {
    if (!entry || await window.ParadiseEcoFlash.sha256Hex(entry.bytes) !== entry.sha256) return;
    rememberedRom = entry;
    renderRememberedRom();
    if (!state.analyzerToken) await openRememberedRom();
  }).catch(() => {});
  refreshRecoveryList().catch(() => {});
  refreshJournal().catch(() => {});
})();
