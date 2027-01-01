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

  const verifyInput = document.getElementById('verify-backup');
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
    firstSavedBackups: new Map(),
    liveBackups: new Map(), // unit_fingerprint -> { bytes, sha256, filename, edition_name, unit_fingerprint, savedToDisk }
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
    totpPinEnabled: false,
    totpPin: '0000',
    totpUtcOff: -8,
    totpAccounts: [], // [{ label, base32_secret }]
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
    totpConfigPanel: document.getElementById('totp-config-panel'),
    optTotpPinOn: document.getElementById('opt-totp-pin-on'),
    totpPinInput: document.getElementById('totp-pin-input'),
    totpUtcSelect: document.getElementById('totp-utc-select'),
    totpAddForm: document.getElementById('totp-add-form'),
    totpUriInput: document.getElementById('totp-uri-input'),
    totpLabelInput: document.getElementById('totp-label-input'),
    totpSecretInput: document.getElementById('totp-secret-input'),
    totpCountHint: document.getElementById('totp-count-hint'),
    totpFormErr: document.getElementById('totp-form-err'),
    totpAccountList: document.getElementById('totp-account-list'),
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
    uartKeepSaves: document.getElementById('uart-keep-saves'),
    uartOnlyChanged: document.getElementById('uart-only-changed'),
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
    step2: document.getElementById('step-2'),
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
      p.only_changed === el.uartOnlyChanged.checked &&
      p.backup_sha256 &&
      bk &&
      bk.savedToDisk === true &&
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
    if (opts.app_totp_vault)
      lines.push(`${opts.totp_accounts.length} accounts · PIN ${opts.totp_pin_enabled ? 'on' : 'off'} · UTC${opts.totp_utc_off >= 0 ? '+' : ''}${opts.totp_utc_off}`);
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
    const s1Done = Boolean(plan);
    const s2Done = Boolean(plan && (bk && bk.savedToDisk && bk.sha256 === plan.backup_sha256));
    const setCls = (node, stateName) => {
      if (!node) return;
      node.classList.toggle('done', stateName === 'done');
      node.classList.toggle('active', stateName === 'active');
    };
    setCls(el.step1, s1Done ? 'done' : 'active');
    setCls(el.step2, s2Done ? 'done' : (s1Done ? 'active' : ''));
    setCls(el.step3, s2Done ? 'active' : '');
  }

  function renderPreflightBox() {
    const plan = state.preflightPlan;
    const backup = currentUnitBackup();
    const needsVerify = Boolean(state.flashDialog && plan && !isTauri && !(backup?.savedToDisk && backup?.sha256 === plan.backup_sha256));
    document.getElementById('verify-row').hidden = !needsVerify;
    if (needsVerify && backup) {
      document.getElementById('verify-backup-label').textContent = `Select ${backup.filename} to verify this snapshot.`;
    }
    el.btnDownloadBackup.hidden = !backup;
    const original = backup && state.firstSavedBackups.get(backup.unit_fingerprint);
    const referenceBackup = document.getElementById('reference-backup');
    referenceBackup.hidden = !original || original.sha256 === backup.sha256;
    referenceBackup.textContent = referenceBackup.hidden
      ? '' : `Earlier verified backup · ${original.filename}`;
    el.dialogRunFlash.textContent = plan?.sectors_to_write === 0 ? 'Finish on device' : 'Write verified update';
    updateUartStepper();
    if (!plan) {
      if (backup) {
        const diskLabel = backup.savedToDisk ? 'Saved & verified on disk' : 'Captured in session';
        el.uartPreflightBox.hidden = false;
        el.uartPreflightDetails.textContent =
          `Session backup:    ${backup.filename} (${diskLabel})\n` +
          `Backup SHA-256:    ${backup.sha256}\n` +
          `Next step:         Choose Prepare device update to review changes.`;
      } else {
        el.uartPreflightBox.hidden = true;
        el.uartPreflightDetails.textContent = '';
      }
      return;
    }
    const ranges = plan.written_ranges.length
      ? plan.written_ranges.map((r) => `${r.region} ${r.label}`).join(', ')
      : 'None (device already matches candidate image)';
    const bkStatus = backup?.savedToDisk && backup?.sha256 === plan.backup_sha256
      ? 'Verified on disk'
      : 'Awaiting Step 2 file confirmation';
    const bkMode = plan.reused_backup ? ' (CRC-matched session backup, skipped re-dump)' : '';
    el.uartPreflightBox.hidden = false;
    el.uartPreflightDetails.textContent =
      `Device:       ${plan.device.edition_name} (Wave ${plan.device.wave}, JEDEC 0x${(plan.device.jedec_id >>> 0).toString(16).toUpperCase()}, 16 MiB @ ${Number(plan.device.baud_rate).toLocaleString()} baud)\n` +
      `Target SHA-256:    ${plan.image_sha256}\n` +
      `Backup SHA-256:    ${plan.backup_sha256}${bkMode}\n` +
      `Protected regions:  Boot/PRAM ${plan.protected_before.boot_pram_sha256.slice(0, 16)}… | DPD ${plan.protected_before.dpd_sha256.slice(0, 16)}… | Saves ${plan.protected_before.saves_sha256.slice(0, 16)}…\n` +
      `Write plan:        ${plan.sectors_to_write} writable sector(s), ${plan.sectors_skipped} skipped, ${plan.protected_scheduled} protected scheduled\n` +
      `Backup file:       ${bkStatus}\n` +
      (plan.order ? `Changes:           ${plan.order.filter(off => off < 0x110000).length} code sectors, ${plan.order.filter(off => off >= 0x111000).length} asset sectors\n` : '') +
      `Target ranges:     ${ranges}`;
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

  const programButtons = document.querySelectorAll('.program-chooser button');
  for (const button of programButtons) button.onclick = () => {
    for (const choice of programButtons) {
      choice.setAttribute('aria-pressed', String(choice === button));
      document.getElementById(choice.getAttribute('aria-controls')).hidden = choice !== button;
    }
  };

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
      const scan = await analyzer.compareScreens(state.lossyPreset, (i, total) => {
        if (key !== previewKey) return false;
        status.textContent = `Comparing image ${i+1} of ${total}…`;
      });
      if (!scan || key !== previewKey) return;
      const {results, frames, menu} = scan;
      if (!frames) { status.textContent = 'This file has no supported full-size images.'; return; }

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
          selector.add(new Option(title + ' ' + (i+1), items.length));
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
        const context = item === menu ? 'English Connection menu assembled from this file. ' :
          `Studio scanned ${frames} frames. `;
        status.textContent = context +
          (item.changed ? `${count} of 16,384 pixels changed in this frame.` : 'No visible changes in this frame.');
      }
      const largest = [];
      for (const item of results) {
        if (!item.error || largest.length === 3) break;
        const similar = largest.some(x => {
          let differences = 0;
          for (let i=0; i<item.before.length; i+=4) {
            if (x.before[i] !== item.before[i] || x.before[i+1] !== item.before[i+1] ||
                x.before[i+2] !== item.before[i+2] || x.before[i+3] !== item.before[i+3]) differences++;
            if (differences > 164) return false;
          }
          return true;
        });
        if (!similar) largest.push(item);
      }
      if (state.neonLayout && menu) {
        selector.add(new Option('Connection menu', items.length));
        items.push(menu);
      }
      group('Most changed', largest);
      const regular = state.neonLayout ? [2511,2513,2515,2512,2514,1303,2267]
        .map(id => results.find(r => r.id === id)).filter(Boolean) : results.slice(Math.floor(results.length/2));
      group(state.neonLayout ? 'Everyday' : 'Other example', regular.filter(r => !items.includes(r)).slice(0,3));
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
        sp = state.spaceAnalyzer.compute(opts);
      } catch (err) {
        buildError = true;
        setStatus(err.message || String(err), 'error');
      }
    }
    if (sp) {
      if (opts.app_pico8) {
        // Match the builder's small-font fallback when the bank just fits.
        const free = sp.xip_slack_total_bytes - sp.xip_slack_added_bytes;
        const fallback = bankSize() > free ? sp.optional_font_bytes || 0 : 0;
        const capacity = Math.max(0, free + fallback);
        if (renderP8Budget(capacity)) buildError = true;
        sp = { ...sp, xip_slack_added_bytes: sp.xip_slack_added_bytes + bankSize() - fallback,
          total_space_saved_bytes: sp.total_space_saved_bytes - bankSize() + fallback };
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
    night.textContent = state.neonLayout ? 'You can select Connection → Download while your pet sleeps. Only emulator tests cover this feature.' : 'Nighttime Download is unavailable for this firmware revision.';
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
      app_totp_vault: programs && state.fineUiEco && state.appTotp,
      app_pico8: programs && state.fineUiEco && state.appPico8,
      totp_pin_enabled: Boolean(state.totpPinEnabled),
      totp_pin: state.totpPin,
      totp_utc_off: Number(state.totpUtcOff),
      totp_accounts: state.totpAccounts.map((a) => ({ label: a.label, base32_secret: a.base32_secret })),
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
    if (unsupported) state.appTotp = state.appPico8 = false;
    if (el.programsCard) el.programsCard.classList.toggle('qol-disabled', Boolean(unsupported));
    if (el.programsMylabNote) el.programsMylabNote.hidden = !unsupported;
    if (el.optAppTotp) { el.optAppTotp.disabled = Boolean(unsupported); el.optAppTotp.checked = state.appTotp; }
    if (el.optAppPico8) { el.optAppPico8.disabled = Boolean(unsupported); el.optAppPico8.checked = state.appPico8; }
    const status = (on, n, unit) => on ? (n ? `On · ${n} ${unit}${n === 1 ? '' : 's'}` : 'On') : 'Off';
    document.getElementById('cart-state').textContent = status(state.appPico8, state.p8Carts.length, 'cart');
    document.getElementById('vault-state').textContent = status(state.appTotp, state.totpAccounts.length, 'account');
    document.getElementById('pin-field').hidden = !state.totpPinEnabled;
    if (el.totpConfigPanel) el.totpConfigPanel.hidden = Boolean(unsupported) || !state.appTotp;
    if (el.pico8ConfigPanel) el.pico8ConfigPanel.hidden = Boolean(unsupported) || !state.appPico8;
    if (el.optTotpPinOn) el.optTotpPinOn.checked = state.totpPinEnabled;
    if (el.totpPinInput) el.totpPinInput.disabled = !state.totpPinEnabled;
    renderP8Budget();
  }

  function clearMenuBackedQol() {
    state.qolAutoSitter = false;
    state.qolWakeShift = false;
    state.qolAlertVolume = false;
    state.qolTelemetryHud = false;
    state.qolTravelFreeze = false;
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
      await loadRomBytes(copy, file.name, state.romName);
    } catch (error) {
      if (token === state.analyzerToken) setStatus(error.message, 'error');
    } finally {
      chooseStock.disabled = false;
    }
  };

  async function loadRomBytes(readBytes, name, backupName) {
    if (state.uartBusy && typeof readBytes === 'function') return;
    upgrade.hidden = true;
    saveSource.textContent = 'Studio keeps your original files and the save on your Tama.';
    const token = ++state.analyzerToken;
    state.romBytes = null;
    state.romName = '';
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
        upgrade.hidden = insp.wave === 'MyLab';
        setStatus(upgrade.hidden ? 'Open an original MyLab file. Studio cannot rebuild a modified MyLab image.' : 'Studio needs the original firmware to rebuild this backup.');
        refreshUI();
        return;
      } else {
        saveSource.textContent = `The new file uses the save from ${backupName || name}. ` +
          (insp.wave === 'MyLab' ? 'MyLab supports file export only.' : 'A device update keeps the current save on your Tama.');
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
  const maxBaud = () => Number(speedSelect.value);
  function connectBrowser(port) {
    return window.ParadiseEcoFlash.connectWebSerial(updateUartProgress, undefined, port, maxBaud(), stats => {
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
    if (busy) linkStats.textContent = '';
    el.uartDialog.setAttribute('closedby', busy ? 'none' : 'any');
    for (const button of el.uartDialog.querySelectorAll('form[method="dialog"] button')) {
      button.disabled = busy;
    }
    el.dialogRunDump.disabled = busy;
    el.dialogRunPreflight.disabled = busy || !canFlashInStudio();
    el.dialogRunFlash.disabled = busy || !canFlashInStudio() || !hasValidPreflightForCurrentBuild();
    el.btnRefreshPorts.disabled = busy;
    el.portSelect.disabled = busy;
    el.uartOnlyChanged.disabled = true;
    verifyInput.disabled = busy;
    el.btnDownloadBackup.disabled = busy;
    // Keep Saves is ALWAYS locked ON in Studio
    el.uartKeepSaves.checked = true;
    el.uartKeepSaves.disabled = true;
  }

  function openUartDialog(focusFlash) {
    if (state.uartBusy) return;
    state.flashDialog = focusFlash;
    linkStats.textContent = '';
    el.dialogRunDump.hidden = focusFlash;
    el.dialogRunPreflight.hidden = el.dialogRunFlash.hidden = !focusFlash;
    document.getElementById('flash-options-box').hidden = !focusFlash;
    document.getElementById('connection-next').textContent = focusFlash
      ? 'Select Back up and check. Review the changes before writing.'
      : 'Select Read 16 MiB to copy the device into Studio. This leaves the device storage unchanged.';
    el.uartProgressWrap.hidden = true;
    el.uartKeepSaves.checked = true;
    el.uartKeepSaves.disabled = true;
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
    if (focusFlash && canFlashInStudio()) {
      (hasValidPreflightForCurrentBuild() ? el.dialogRunFlash : el.dialogRunPreflight).focus();
    }
  }

  async function recordLiveBackup(bytes, edName, savedToDisk = false) {
    const bpSha = await window.ParadiseEcoFlash.sha256Hex(bytes.subarray(0, 0x11000));
    const dpdSha = await window.ParadiseEcoFlash.sha256Hex(bytes.subarray(0x110000, 0x111000));
    const fullSha = await window.ParadiseEcoFlash.sha256Hex(bytes);
    const fp = `${bpSha}:${dpdSha}`;
    const current = state.liveBackups.get(fp);
    if (current?.sha256 === fullSha) return current;
    const stamp = new Date().toISOString().replace(/[:.]/g, '-').slice(0, 19);
    const kind = state.firstSavedBackups.has(fp) ? 'DeviceSnapshot' : 'PreFlashBackup';
    const filename = `Paradise_${edName.replace(/[^A-Za-z0-9]+/g, '_')}_${kind}_${stamp}_${fullSha.slice(0, 8)}.bin`;
    const entry = { bytes, sha256: fullSha, filename, edition_name: edName, unit_fingerprint: fp, savedToDisk: Boolean(savedToDisk) };
    state.liveBackups.set(fp, entry);
    return entry;
  }

  function rememberVerifiedBackup(backup) {
    if (!state.firstSavedBackups.has(backup.unit_fingerprint)) {
      const { sha256, filename } = backup;
      state.firstSavedBackups.set(backup.unit_fingerprint, { sha256, filename });
    }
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
        const port = await window.ParadiseEcoFlash.requestWebSerialPort();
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
      const bk = await recordLiveBackup(romBytes, edName, false);
      setUartLog(`Studio read 16 MiB from ${edName}.`, 'success');
      await loadRomBytes(romBytes, bk.filename);
      if (el.uartDialog.open) el.uartDialog.close('dumped');
    } catch (err) {
      setUartLog(`Studio could not read the device. ${err.message || err}`, 'error');
    } finally {
      setUartBusy(false);
    }
  }

  async function runUartPreflight() {
    if (state.uartBusy || !canFlashInStudio()) return;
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
      const onlyChanged = el.uartOnlyChanged.checked;
      state.preflightPlan = null;
      verifyInput.value = '';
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
            only_changed: onlyChanged,
            keep_saves: true,
            verify_after: true,
            expected_image_sha256: artifact.outputSha256,
          },
        });
        plan = res.plan;
        if (res.backup_bytes) capturedBackupBytes = new Uint8Array(res.backup_bytes);
      } else {
        setUartLog('Studio is connecting to your Tama for backup.');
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
            knownBackup: existingBk?.bytes || null,
            studio: true,
            only_changed: onlyChanged,
            keep_saves: true,
          }, updateUartProgress, undefined);
          capturedBackupBytes = plan.backup_bytes || null;
        } finally {
          await dev.close();
        }
      }

      let unitBk = state.liveBackups.get(plan.unit_fingerprint) || null;
      const alreadyVerifiedSameBackup = Boolean(unitBk && unitBk.sha256 === plan.backup_sha256 && unitBk.savedToDisk);
      if (capturedBackupBytes && !alreadyVerifiedSameBackup) {
        unitBk = await recordLiveBackup(capturedBackupBytes, plan.device.edition_name, false);
      }
      if (!unitBk || unitBk.sha256 !== plan.backup_sha256) {
        throw new Error('Verified 16 MiB pre-flash backup missing for this device. Re-run Preflight.');
      }
      if (!unitBk.savedToDisk) {
        setUartLog('Studio is saving the 16 MiB backup.');
        const savedOk = await savePatchedRom(unitBk.bytes, unitBk.filename);
        if (!savedOk) {
          throw new Error('You canceled the backup. Save a full backup before writing firmware.');
        }
        unitBk.savedToDisk = isTauri;
        if (unitBk.savedToDisk) rememberVerifiedBackup(unitBk);
      }

      state.preflightPlan = plan;
      renderPreflightBox();
      if (plan.sectors_to_write === 0) {
        setUartLog('Your Tama already matches this file. ' + (unitBk.savedToDisk
          ? 'Choose Finish on device to exit the flash session without writing.'
          : 'Confirm your backup to enable Finish on device.'), 'success');
        return;
      }
      const counts = `Studio will write ${plan.sectors_to_write} sectors at ${Number(plan.device.baud_rate).toLocaleString()} baud. `;
      setUartLog(counts + (unitBk.savedToDisk ? 'Review the changes before writing.' : 'Select your downloaded backup to verify it.'));
    } catch (err) {
      state.preflightPlan = null;
      renderPreflightBox();
      setUartLog(`Studio stopped before writing. ${err.message || err}`, 'error');
    } finally {
      setUartBusy(false);
    }
  }

  async function runUartFlash() {
    if (state.uartBusy || !canFlashInStudio()) return;
    if (!hasValidPreflightForCurrentBuild()) {
      setUartLog('Studio needs a new backup check. Run "1. Back up and check" first.', 'error');
      return;
    }
    setUartBusy(true);
    try {
      const artifact = state.builtArtifact;
      const plan = state.preflightPlan;
      const backup = state.liveBackups.get(plan.unit_fingerprint);
      if (!backup || !backup.savedToDisk) {
        throw new Error('Verified on-disk 16 MiB pre-flash backup missing for this device. Re-run Preflight.');
      }

      setUartLog('Connecting to Paradise to execute verified write plan...');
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
        state.selectedSerialPort = port;
        let dev;
        try {
          dev = await connectBrowser(port);
        } catch (connErr) {
          state.selectedSerialPort = null;
          throw connErr;
        }
        try {
          report = await dev.flash(artifact.patchedBytes, {
            studio: true,
            only_changed: plan.only_changed,
            keep_saves: true,
            verify_after: true,
            diskBackup: new Uint8Array(await backup.diskFile.arrayBuffer()),
            plan,
          }, updateUartProgress, undefined);
        } finally {
          await dev.close();
        }
      }
      const secs = (report.elapsed_ms / 1000).toFixed(1);
      const summary = report.sectors_written
        ? `Studio verified ${report.sectors_written} written sectors on ${report.device.edition_name} in ${secs} seconds at ${Number(report.device.baud_rate).toLocaleString()} baud. All protected regions matched. `
        : 'Your Tama already matches this update. Studio verified the protected data. ';
      const finished = report.finalization === 'acknowledged';
      const detail = report.finalization === 'rejected' ? 'The device rejected the finish command.' : 'Studio could not confirm the finish command.';
      const result = summary + (finished
        ? 'Hold C to leave the flash tool. Choose CONTINUE to check your save.'
        : `${detail} Keep your Tama powered on and retain the verified backup. Studio confirmed the flash bytes.`);
      setUartLog(result, finished ? 'success' : 'warning');
      setStatus(result, finished ? 'success' : 'warning');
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
    if (isTauri) {
      el.dialogRunFlash.textContent = '2. Write firmware';
      el.step2.hidden = true;
      el.step3.querySelector('.step-num').textContent = '2';
    }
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
    if (el.optAppTotp) {
      el.optAppTotp.addEventListener('change', () => {
        state.appTotp = el.optAppTotp.checked;
        if (state.appTotp) ensureFineUiForQol();
        invalidateBuildAndPreflight();
        refreshUI();
        syncTotpTicker();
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
    if (el.optTotpPinOn) {
      el.optTotpPinOn.addEventListener('change', () => {
        state.totpPinEnabled = el.optTotpPinOn.checked;
        invalidateBuildAndPreflight();
        refreshUI();
      });
    }
    if (el.totpPinInput) {
      el.totpPinInput.addEventListener('input', () => {
        const clean = el.totpPinInput.value.replace(/\D/g, '').slice(0, 4);
        el.totpPinInput.value = clean;
        state.totpPin = clean;
        el.totpPinInput.setCustomValidity(clean.length === 4 ? '' : 'Enter exactly four digits.');
        invalidateBuildAndPreflight();
        refreshUI();
      });
      el.totpPinInput.addEventListener('blur', () => {
        if (state.totpPinEnabled && !/^\d{4}$/.test(el.totpPinInput.value)) {
          el.totpPinInput.setCustomValidity('Enter exactly 4 numeric digits (0-9).');
          el.totpPinInput.reportValidity();
        } else {
          el.totpPinInput.setCustomValidity('');
        }
      });
    }
    if (el.totpUtcSelect) {
      const local = -new Date().getTimezoneOffset() / 60;
      const useLocal = document.getElementById('use-local-time');
      if (Number.isInteger(local) && local >= -12 && local <= 14) {
        useLocal.textContent = `Use local UTC${local >= 0 ? '+' : ''}${local}`;
        useLocal.hidden = false;
        useLocal.onclick = () => {
          el.totpUtcSelect.value = String(local);
          el.totpUtcSelect.dispatchEvent(new Event('change'));
        };
      } else {
        document.getElementById('clock-help').textContent = 'Only whole-hour offsets are supported. Set the Tama clock to a matching time zone before using codes.';
      }
      for (let h = -12; h <= 14; h++) {
        const opt = document.createElement('option');
        opt.value = String(h);
        opt.textContent = `UTC${h >= 0 ? '+' : ''}${h}`;
        if (h === state.totpUtcOff) opt.selected = true;
        el.totpUtcSelect.appendChild(opt);
      }
      el.totpUtcSelect.addEventListener('change', () => {
        state.totpUtcOff = parseInt(el.totpUtcSelect.value, 10) || 0;
        invalidateBuildAndPreflight();
        refreshUI();
      });
    }
    if (el.totpUriInput) {
      el.totpUriInput.addEventListener('input', () => {
        const raw = el.totpUriInput.value.trim();
        if (el.totpFormErr) el.totpFormErr.hidden = true;
        if (!raw) return;
        try {
          const { label, secret } = parseTotpUri(raw);
          if (label) el.totpLabelInput.value = label.slice(0, 10);
          el.totpSecretInput.value = secret;
        } catch (error) {
          showTotpError(error.message);
        }
      });
    }
    if (el.totpAddForm) {
      el.totpAddForm.addEventListener('submit', (e) => {
        e.preventDefault();
        if (el.totpFormErr) el.totpFormErr.hidden = true;
        try {
          const uri = el.totpUriInput.value.trim();
          if (uri) parseTotpUri(uri);
        } catch (error) {
          showTotpError(error.message);
          return;
        }
        if (state.totpAccounts.length >= 8) {
          showTotpError('Maximum 8 accounts per vault reached. Remove one before adding another.');
          return;
        }
        const label = (el.totpLabelInput.value || '').trim().toUpperCase().slice(0, 10);
        const secret = (el.totpSecretInput.value || '').replace(/[\s-]/g, '').toUpperCase();
        if (!/^[A-Z0-9 -]{1,10}$/.test(label)) {
          showTotpError('Use 1–10 letters, digits, spaces or hyphens for the account name.');
          el.totpLabelInput.focus();
          return;
        }
        const dec = window.ParadiseEcoEngine?.decodeBase32?.(secret) || new Uint8Array(0);
        if (!dec.length) {
          showTotpError('Enter a valid Base32 secret of up to 32 letters A–Z or digits 2–7.');
          el.totpSecretInput.focus();
          return;
        }
        state.totpAccounts.push({ label, base32_secret: secret });
        el.totpUriInput.value = '';
        document.getElementById('import-link').open = false;
        el.totpLabelInput.value = '';
        el.totpSecretInput.value = '';
        renderTotpAccounts();
        syncTotpTicker();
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

    el.uartOnlyChanged.addEventListener('change', () => {
      state.preflightPlan = null;
      renderPreflightBox();
      el.dialogRunFlash.disabled = state.uartBusy || !canFlashInStudio() || !hasValidPreflightForCurrentBuild();
    });

    verifyInput.addEventListener('change', async () => {
      const plan = state.preflightPlan;
      const bk = currentUnitBackup();
      const file = verifyInput.files[0];
      if (!plan || !bk || state.uartBusy) return;
      bk.savedToDisk = false;
      bk.diskFile = null;
      setUartBusy(true);
      try {
        if (!file || file.size !== bk.bytes.length ||
            await window.ParadiseEcoFlash.sha256Hex(new Uint8Array(await file.arrayBuffer())) !== plan.backup_sha256)
          throw new Error(`File does not match the current snapshot. Select ${bk.filename}.`);
        if (state.preflightPlan !== plan) throw new Error('Run preflight again.');
        bk.savedToDisk = true;
        bk.diskFile = file;
        rememberVerifiedBackup(bk);
        setUartLog('The backup matches. Review the changes before writing.', 'success');
      } catch (err) {
        setUartLog(err.message, 'error');
      } finally {
        verifyInput.value = '';
        renderPreflightBox();
        setUartBusy(false);
      }
    });

    el.btnDownloadBackup.addEventListener('click', async () => {
      const bk = currentUnitBackup();
      if (bk) {
        try {
          const savedOk = await savePatchedRom(bk.bytes, bk.filename);
          if (savedOk && isTauri) {
            bk.savedToDisk = true;
            rememberVerifiedBackup(bk);
            refreshUI();
          }
          renderPreflightBox();
        } catch (error) {
          setUartLog(error.message || String(error), 'error');
        }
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
  let totpTickerId = null;

  function parseTotpUri(raw) {
    let uri;
    try {
      uri = new URL(raw);
    } catch {
      throw new Error('Enter a valid otpauth://totp URI.');
    }
    const params = uri.searchParams;
    if (uri.protocol !== 'otpauth:' || uri.hostname !== 'totp'
        || (params.get('algorithm') ?? 'SHA1').toUpperCase() !== 'SHA1'
        || (params.get('digits') ?? '6') !== '6'
        || (params.get('period') ?? '30') !== '30') {
      throw new Error('This device uses SHA-1 TOTP with six digits and a 30-second period.');
    }
    const secret = (params.get('secret') || '').replace(/[\s-]/g, '').toUpperCase();
    if (!window.ParadiseEcoEngine.decodeBase32(secret).length) {
      throw new Error('The URI needs a valid Base32 secret of up to 32 characters.');
    }
    let label;
    try {
      label = decodeURIComponent(uri.pathname.replace(/^\/+/, ''));
    } catch {
      throw new Error('The URI account label is invalid.');
    }
    return { label: (params.get('issuer') || label.split(':')[0]).trim().toUpperCase(), secret };
  }

  function showTotpError(msg) {
    if (!el.totpFormErr) return;
    el.totpFormErr.textContent = msg;
    el.totpFormErr.hidden = false;
  }

  function showP8Error(msg) {
    if (!el.p8Err) return;
    el.p8Err.textContent = msg;
    el.p8Err.hidden = !msg;
  }

  function syncTotpTicker() {
    const need = Boolean(state.appTotp && state.totpAccounts.length > 0);
    if (need && !totpTickerId) {
      totpTickerId = setInterval(updateTotpCodesLive, 1000);
    } else if (!need && totpTickerId) {
      clearInterval(totpTickerId);
      totpTickerId = null;
    }
  }

  function updateTotpCodesLive() {
    if (!el.totpAccountList || !window.ParadiseEcoEngine?.computeTotpNow) return;
    const nowSec = Math.floor(Date.now() / 1000);
    el.totpAccountList.querySelectorAll('.totp-item').forEach((li, idx) => {
      const acct = state.totpAccounts[idx];
      if (!acct) return;
      const res = window.ParadiseEcoEngine.computeTotpNow(acct.base32_secret, nowSec);
      const codeEl = li.querySelector('.totp-code');
      const remEl = li.querySelector('.totp-rem');
      if (codeEl && res) codeEl.textContent = `${res.code.slice(0, 3)} ${res.code.slice(3)}`;
      if (remEl && res) remEl.textContent = `${res.remaining}s`;
    });
  }

  function renderTotpAccounts() {
    if (!el.totpAccountList) return;
    el.totpAccountList.innerHTML = '';
    if (el.totpCountHint) {
      el.totpCountHint.textContent = state.totpAccounts.length
        ? `${state.totpAccounts.length} / 8 accounts`
        : 'You can add up to eight accounts.';
    }
    const nowSec = Math.floor(Date.now() / 1000);
    state.totpAccounts.forEach((acct, idx) => {
      const li = document.createElement('li');
      li.className = 'totp-item';
      const meta = document.createElement('div');
      meta.className = 'totp-item-meta';
      const lbl = document.createElement('input');
      lbl.type = 'text';
      lbl.className = 'totp-item-lbl';
      lbl.maxLength = 10;
      lbl.value = acct.label;
      lbl.setAttribute('aria-label', 'Account name ' + (idx + 1));
      lbl.autocomplete = 'off';
      lbl.spellcheck = false;
      lbl.title = 'Enter to keep the name, Escape to cancel';
      lbl.addEventListener('change', () => {
        const next = lbl.value.trim().toUpperCase();
        if (!/^[A-Z0-9 -]{1,10}$/.test(next)) {
          lbl.value = acct.label;
          sub.textContent = 'Name kept. Use letters, numbers, spaces or hyphens.';
          return;
        }
        acct.label = next;
        lbl.value = next;
        sub.textContent = 'Name updated';
        rm.setAttribute('aria-label', `Remove ${acct.label}`);
        invalidateBuildAndPreflight();
        refreshUI();
      });
      lbl.addEventListener('input', () => { sub.textContent = 'Enter to save · Esc to cancel'; });
      lbl.addEventListener('keydown', (event) => {
        if (event.key === 'Enter') lbl.blur();
        if (event.key === 'Escape') {
          lbl.value = acct.label;
          sub.textContent = 'Name on Tama';
          lbl.blur();
        }
      });
      const sub = document.createElement('span');
      sub.className = 'totp-item-sub';
      sub.setAttribute('role', 'status');
      sub.textContent = 'Name on Tama';
      meta.classList.add('field-heading');
      meta.append(sub, lbl);

      const live = document.createElement('div');
      live.className = 'totp-live-box';
      const res = window.ParadiseEcoEngine?.computeTotpNow?.(acct.base32_secret, nowSec);
      const code = document.createElement('span');
      code.className = 'totp-code';
      code.textContent = res ? `${res.code.slice(0, 3)} ${res.code.slice(3)}` : '------';
      const rem = document.createElement('span');
      rem.className = 'totp-rem';
      rem.textContent = res ? `${res.remaining}s` : '';
      const rm = document.createElement('button');
      rm.type = 'button';
      rm.className = 'mini-chip';
      rm.textContent = 'Remove';
      rm.setAttribute('aria-label', `Remove ${acct.label}`);
      rm.addEventListener('click', () => {
        state.totpAccounts.splice(idx, 1);
        renderTotpAccounts();
        syncTotpTicker();
        invalidateBuildAndPreflight();
        refreshUI();
      });
      live.append(code, rem, rm);
      li.append(meta, live);
      el.totpAccountList.appendChild(li);
    });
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
    return state.p8Carts.reduce((n, c) => n + c.compiledLen, state.p8Carts.length ? 72 : 0);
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
})();
