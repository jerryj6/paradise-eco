/**
 * Paradise Eco — Studio Controller
 *
 * Bridges the Bandai Gingham Pill UI to either:
 *   1. Native Tauri v2 Rust backend (`paradise-core`, native serialport UART)
 *   2. Pure browser engine (`ParadiseEcoEngine` + Web Serial `ParadiseEcoFlash`)
 */
(function () {
  'use strict';

  const isTauri = Boolean(window.__TAURI_INTERNALS__ && window.__TAURI_INTERNALS__.invoke);
  const tauriInvoke = (cmd, args) => window.__TAURI_INTERNALS__.invoke(cmd, args);
  const ALL_LANGS = ['JP', 'EN', 'FR', 'DE', 'PT', 'ES', 'IT', 'ZH', 'KO'];

  const state = {
    romBytes: null,
    romName: '',
    inspection: null,
    lastPatchedBytes: null,
    lastReport: null,
    profile: 'space_compactor',
    powerCore: false,
    fineUiEco: false,
    compactArc2: true,
    wave3Lz4All: false,
    pruneFonts: false,
    keepLangs: new Set(['EN']),
    qolWakeFix: false,
    qolAutoSitter: false,
    qolDayPass: false,
    qolWakeShift: false,
    qolNoPenalty: false,
    qolAlertVolume: false,
    qolTelemetryHud: false,
    qolTravelFreeze: false,
    spaceAnalyzer: null,
    analyzerToken: 0,
    uartBusy: false,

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
    uartProgressWrap: document.getElementById('uart-progress-wrap'),
    uartProgressLabel: document.getElementById('uart-progress-label'),
    uartProgressPct: document.getElementById('uart-progress-pct'),
    uartProgressBar: document.getElementById('uart-progress-bar'),
    uartLog: document.getElementById('uart-log'),
    dialogRunDump: document.getElementById('dialog-run-dump'),
    dialogRunFlash: document.getElementById('dialog-run-flash'),
  };

  /* ---- Live Flash Space & Hardware Settings ---- */
  function fmtMiB(bytes) {
    return `${(bytes / 1048576).toFixed(2)} MiB`;
  }

  function fmtKiB(bytes) {
    return `${Math.round(bytes / 1024)} KB`;
  }

  function fmtSizeCompact(bytes) {
    const abs = Math.abs(bytes);
    if (abs >= 1048576) return `${(bytes / 1048576).toFixed(2)} MiB`;
    return `${Math.round(bytes / 1024)} KB`;
  }

  function estimatePreviewSavings() {
    const kept = state.keepLangs;
    const hasCjk = kept.has('ZH') || kept.has('KO');
    const hasJp = kept.has('JP');
    const arc2Base = state.compactArc2 ? 414000 : 0;
    const lz4Est = state.compactArc2 ? (state.wave3Lz4All ? 1372000 : 370000) : 0;
    const lz4Extra = 1002000;
    const langTextSaved = (9 - kept.size) * 26000;
    let fontSaved = 0;
    if (state.pruneFonts) {
      if (kept.size === 9) fontSaved = 375000;
      else if (hasCjk) fontSaved = 470000;
      else if (hasJp) fontSaved = 560000;
      else fontSaved = 590000;
    }
    const anyQol = Boolean(
      state.qolWakeFix || state.qolAutoSitter || state.qolDayPass || state.qolWakeShift ||
      state.qolNoPenalty || state.qolAlertVolume || state.qolTelemetryHud || state.qolTravelFreeze
    );
    const xipAdded = state.powerCore || state.fineUiEco || anyQol ? 10280 : 0;
    const reclaimed = arc2Base + lz4Est + langTextSaved + fontSaved;
    const totalBudget = 0xD29000 - 0x111000;
    const origArc = 11755956;
    const newArc = Math.max(0, origArc - reclaimed);
    const origFree = Math.max(0, totalBudget - origArc);
    return {
      arc2Base,
      lz4Est,
      lz4Extra,
      langTextSaved,
      fontSaved,
      reclaimed,
      xipAdded,
      xipTotal: 49152,
      totalBudget,
      newArc,
      origFree,
      freeAfter: Math.max(0, totalBudget - newArc),
      netSaved: reclaimed - xipAdded,
    };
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

  function refreshImpactStats(opts) {
    const scalesClock = opts.power_core && opts.profile === 'safe_max_v3';
    // Sonix SNC7340 datasheet, table 6–4 (Core 0 CoreMark, typical supply current).
    // https://www.sonix.com.tw/files/1/3B1D672B0FE3BBF4E060007F01005641#page=80
    const clockSavings = Math.round((1 - 1.58 / 12) * 100);
    el.statPower.textContent = scalesClock ? `~${clockSavings}%` : '0%';
    el.statPowerDetail.textContent = scalesClock ? 'Dimmed MAX idle' : 'Stock clock';
    el.statPower.title = scalesClock
      ? 'Sonix typical MCU draw is 1.58 mA at 12 MHz IHRC versus 12 mA at 96 MHz PLL under CoreMark. This estimate covers the clock change.'
      : 'This estimate covers clock scaling. The stock clock is retained in this build.';

    const oneStripSavings = 100 * (1 - 1 / 32);
    el.statDma.textContent = opts.power_core ? `${oneStripSavings.toFixed(1)}%` : '0%';
    el.statDmaDetail.textContent = opts.power_core ? 'One strip vs. full' : 'Full frames';
    el.statDma.title = opts.power_core
      ? 'One changed strip sends 1/32 of a full frame. Savings depend on how many rows the update covers.'
      : 'The stock LCD path sends full frames.';
  }

  function refreshUI() {
    const keptArr = ALL_LANGS.filter((c) => state.keepLangs.has(c));
    const fallback = keptArr.includes('EN') ? 'EN' : keptArr[0];
    const opts = buildPatchOptions();

    if (keptArr.length === 9) {
      el.langSummary.innerHTML = 'Keeping <strong>All 9 languages</strong> (full stock localization)';
    } else {
      el.langSummary.innerHTML = `Keeping <strong>${keptArr.join(' + ')}</strong> (dropped slots safely aliased to ${fallback})`;
    }

    refreshImpactStats(opts);
    const isMylab = state.inspection?.wave === 'MyLab';
    el.optFineUi.disabled = !state.powerCore;
    el.optWave3Lz4.disabled = !state.compactArc2;
    el.rowWave3Lz4.classList.toggle('disabled', !state.compactArc2);
    document.querySelectorAll('[data-preset]').forEach((button) => {
      button.classList.toggle('active', button.dataset.preset === state.profile);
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
    } else {
      const est = estimatePreviewSavings();
      el.optWave3Lz4.disabled = !state.compactArc2;
      el.rowWave3Lz4.classList.toggle('disabled', !state.compactArc2);
      el.valArc2Est.textContent = state.compactArc2 ? `~+${fmtSizeCompact(est.arc2Base)}` : 'Off';
      el.valLz4Est.textContent = state.compactArc2 ? `~+${fmtSizeCompact(est.lz4Est)}` : 'Off';
      el.valLz4Extra.textContent = state.compactArc2 && !state.wave3Lz4All
        ? `~+${fmtSizeCompact(est.lz4Extra)} more`
        : '';
      el.valFontEst.textContent = state.pruneFonts ? `~+${fmtSizeCompact(est.fontSaved)}` : 'Off';
      el.langSavingsEst.innerHTML = `Reclaims <strong>~+${fmtSizeCompact(est.langTextSaved + est.fontSaved)}</strong> (strings + glyphs)`;

      el.budgetTitle.textContent = `Flash space before saves (${fmtMiB(est.totalBudget)})`;
      el.freeHighlight.textContent = `~${fmtMiB(est.freeAfter)} free`;
      el.spaceModeBadge.textContent = 'Preview';
      el.spaceModeBadge.className = 'meter-badge preview';
      setMeterSegments(est.newArc, est.reclaimed, est.origFree, est.totalBudget);
      el.legUsed.textContent = `~${fmtMiB(est.newArc)}`;
      el.legSaved.textContent = `~+${fmtSizeCompact(est.reclaimed)}`;
      el.legFree.textContent = `~${fmtMiB(est.origFree)}`;
      el.xipUsedInfo.textContent = est.xipAdded > 0
        ? `~+${fmtSizeCompact(est.xipAdded)}`
        : '0 B';
      el.xipFreeInfo.textContent = '—';
      const netPrefix = est.netSaved >= 0 ? '+' : '';
      el.xipDeltaInfo.textContent = `~${netPrefix}${fmtSizeCompact(est.netSaved)}`;
    }

    state.buildError = buildError;
    el.btnBuild.disabled = !state.romBytes || state.buildError;
    el.btnFlash.disabled = !canFlashInStudio();
    el.dialogRunFlash.disabled = state.uartBusy || !canFlashInStudio();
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
    return {
      profile: state.profile,
      power_core: state.powerCore,
      fine_ui_eco: state.fineUiEco,
      compact_arc2: state.compactArc2,
      wave3_lz4_all_sprites: state.wave3Lz4All,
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
      state.qolNoPenalty &&
      state.qolAlertVolume &&
      state.qolTelemetryHud &&
      state.qolTravelFreeze;
    el.btnQolBalanced.classList.toggle('active', !isMylab && isBalanced);
    el.btnQolOff.classList.toggle('active', !isMylab && !anyQol);
    el.btnQolBalanced.disabled = Boolean(isMylab);
    el.btnQolOff.disabled = Boolean(isMylab);

    el.optQolWakeFix.checked = state.qolWakeFix;
    el.optQolAutoSitter.checked = state.qolAutoSitter;
    el.optQolDayPass.checked = state.qolDayPass;
    el.optQolWakeShift.checked = state.qolWakeShift;
    el.optQolNoPenalty.checked = state.qolNoPenalty;
    el.optQolAlertVolume.checked = state.qolAlertVolume;
    el.optQolTelemetryHud.checked = state.qolTelemetryHud;
    el.optQolTravelFreeze.checked = state.qolTravelFreeze;
  }

  function clearMenuBackedQol() {
    state.qolAutoSitter = false;
    state.qolWakeShift = false;
    state.qolAlertVolume = false;
    state.qolTelemetryHud = false;
    state.qolTravelFreeze = false;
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

  /* ---- ROM Loading & Inspection ---- */
  async function loadRomBytes(readBytes, name) {
    if (state.uartBusy && typeof readBytes === 'function') return;
    const token = ++state.analyzerToken;
    state.romBytes = null;
    state.inspection = null;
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
      state.spaceAnalyzer = window.ParadiseEcoEngine.createSpaceAnalyzer(bytes);
      state.romBytes = bytes;
      state.romName = name;
      state.inspection = insp;
      state.lastPatchedBytes = null;
      state.lastReport = null;

      el.dropzone.classList.add('loaded');
      el.romName.textContent = `${name} — ${insp.edition}`;
      el.romMeta.textContent = `16.00 MiB · CRC ${insp.arc2_checksum_ok ? 'OK' : 'WARN'} · ${insp.sprite_count.toLocaleString()} sprites · ${insp.language_count} langs · ${fmtMiB(insp.free_flash_before_saves)} free`;
      el.waveTag.textContent = insp.wave_label.toUpperCase();
      el.waveTag.classList.toggle('ok', !insp.already_patched);

      if (insp.already_patched) {
        setStatus(`Loaded ${insp.edition} (already contains Paradise Eco payload). Drop an unmodified stock ROM to re-patch.`, 'error');
      } else {
        setStatus(`Loaded ${insp.edition} (${insp.wave_label}). Choose a build and save the result.`, 'success');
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
      }).catch(() => {});
    } catch (err) {
      if (token !== state.analyzerToken) return;
      setStatus(`Could not load ROM: ${err.message || err}`, 'error');
    }
  }

  /* ---- Patch Execution (Native Rust via Tauri OR Pure Browser JS) ---- */
  async function runPatchBuild() {
    if (!state.romBytes) throw new Error('Load or dump a 16 MiB ROM first.');
    const opts = buildPatchOptions();
    setStatus('Building and checking the ROM…');
    el.btnBuild.disabled = true;
    el.btnFlash.disabled = true;

    try {
      const t0 = performance.now();
      let patchedBytes, report;
      if (isTauri) {
        const res = await tauriInvoke('patch_rom_bytes', { rom: Array.from(state.romBytes), opts });
        patchedBytes = new Uint8Array(res.patched);
        report = res.report;
      } else {
        const res = await window.ParadiseEcoEngine.patchRom(state.romBytes, opts);
        patchedBytes = res.patched;
        report = res.report;
      }
      const ms = Math.round(performance.now() - t0);
      state.lastPatchedBytes = patchedBytes;
      state.lastReport = report;
      setStatus(
        `Built ${report.edition} (${report.wave_label}) in ${ms} ms. ${fmtMiB(report.free_flash_before_saves)} free before saves. Image checks passed.`,
        'success'
      );
      refreshUI();
      return { patchedBytes, report };
    } finally {
      el.btnBuild.disabled = !state.romBytes || state.buildError;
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
      if (savedPath) setStatus(`Saved to ${savedPath}.`, 'success');
      return;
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
  }

  /* ---- UART Modal & Progress Handling ---- */
  function updateUartProgress(p) {
    el.uartProgressWrap.hidden = false;
    const pct = p.total > 0 ? Math.min(100, Math.round((p.done / p.total) * 100)) : 0;
    el.uartProgressBar.value = pct;
    el.uartProgressLabel.textContent = p.message || p.phase;
    el.uartProgressPct.textContent = `${pct}%`;
  }

  async function refreshNativePorts() {
    if (!isTauri) return;
    try {
      const ports = await tauriInvoke('list_uart_ports');
      el.portSelect.innerHTML = '';
      if (!ports.length) {
        const opt = document.createElement('option');
        opt.value = '';
        opt.textContent = 'No USB-UART adapters detected (connect adapter and click Refresh)';
        el.portSelect.appendChild(opt);
      } else {
        for (const p of ports) {
          const opt = document.createElement('option');
          opt.value = p.name;
          opt.textContent = `${p.name} — ${p.description}`;
          el.portSelect.appendChild(opt);
        }
      }
    } catch (err) {
      setUartLog(`Failed to scan serial ports: ${err}`, 'error');
    }
  }

  function canFlashInStudio() {
    return Boolean(state.romBytes && state.inspection && !state.buildError && !state.inspection.already_patched && state.inspection.wave !== 'MyLab');
  }

  function setUartBusy(busy) {
    state.uartBusy = busy;
    el.uartDialog.setAttribute('closedby', busy ? 'none' : 'any');
    for (const button of el.uartDialog.querySelectorAll('form[method="dialog"] button')) {
      button.disabled = busy;
    }
    el.dialogRunDump.disabled = busy;
    el.dialogRunFlash.disabled = busy || !canFlashInStudio();
    el.btnRefreshPorts.disabled = busy;
    el.portSelect.disabled = busy;
    el.uartOnlyChanged.disabled = busy;
    el.uartKeepSaves.disabled = busy;
  }

  function openUartDialog(focusFlash) {
    if (state.uartBusy) return;
    el.uartProgressWrap.hidden = true;
    setUartLog(state.inspection?.wave === 'MyLab' ? 'Direct MyLab flashing is disabled in Studio.' : '');
    el.dialogRunFlash.disabled = state.uartBusy || !canFlashInStudio();
    if (isTauri) {
      el.nativePortRow.hidden = false;
      refreshNativePorts();
    } else {
      el.nativePortRow.hidden = true;
      if (!window.ParadiseEcoFlash.isSupported()) {
        setUartLog('Web Serial is unavailable in this browser. Use Chrome/Edge or the native Paradise Eco desktop app.', 'error');
      }
    }
    el.uartDialog.showModal();
    if (focusFlash && state.romBytes) el.dialogRunFlash.focus();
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
        const res = await tauriInvoke('uart_dump_rom', { port });
        romBytes = new Uint8Array(res.rom);
        edName = res.device.edition_name;
      } else {
        const dev = await window.ParadiseEcoFlash.connectWebSerial(updateUartProgress, undefined);
        try {
          edName = dev.info.edition_name;
          romBytes = await dev.dump(updateUartProgress, undefined);
        } finally {
          await dev.close();
        }
      }
      const dumpName = `Paradise_${edName.replace(/[^A-Za-z0-9]+/g, '_')}_LiveDump.bin`;
      setUartLog(`✓ Dumped 16.00 MiB (${edName}) cleanly! Loading into studio...`, 'success');
      await loadRomBytes(romBytes, dumpName);
      if (el.uartDialog.open) el.uartDialog.close('dumped');
    } catch (err) {
      setUartLog(`Dump failed: ${err.message || err}`, 'error');
    } finally {
      setUartBusy(false);
    }
  }

  async function runUartFlash() {
    if (state.uartBusy || !canFlashInStudio()) return;
    setUartBusy(true);
    try {
      const port = isTauri ? el.portSelect.value : await window.ParadiseEcoFlash.requestWebSerialPort();
      if (!port) throw new Error('Select a USB-UART serial port first.');
      setUartLog('Building patched ROM with current settings...');
      const { patchedBytes } = await runPatchBuild();
      const flashOpts = {
        only_changed: el.uartOnlyChanged.checked,
        keep_saves: el.uartKeepSaves.checked,
        verify_after: true,
      };
      setUartLog('Connecting to Tamagotchi Paradise and negotiating flasher speed...');
      let report;
      if (isTauri) {
        report = await tauriInvoke('uart_flash_rom', { port, rom: Array.from(patchedBytes), opts: flashOpts });
      } else {
        const dev = await window.ParadiseEcoFlash.connectWebSerial(updateUartProgress, undefined, port);
        try {
          report = await dev.flash(patchedBytes, flashOpts, updateUartProgress, undefined);
        } finally {
          await dev.close();
        }
      }
      const secs = (report.elapsed_ms / 1000).toFixed(1);
      const summary = `✓ Flashed ${report.device.edition_name} in ${secs}s (${report.sectors_written} sectors written, ${report.sectors_skipped} unchanged skipped, ${report.sectors_kept_saves} save sectors preserved, ${report.verified_blocks} 64KB blocks CRC-verified). Power-cycle to enjoy!`;
      setUartLog(summary, 'success');
      setStatus(summary, 'success');
    } catch (err) {
      setUartLog(`Flash failed: ${err.message || err}`, 'error');
    } finally {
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
    el.runtimeBadge.textContent = isTauri ? 'Native UART Auto-Speed' : (window.ParadiseEcoFlash.isSupported() ? 'Web Serial Auto-Speed' : 'Desktop / Chrome UART');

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

    // Presets
    document.querySelectorAll('[data-preset]').forEach((btn) => {
      btn.addEventListener('click', () => {
        const p = btn.dataset.preset;
        state.profile = p;
        document.querySelectorAll('[data-preset]').forEach((b) => b.classList.toggle('active', b === btn));
        if (p === 'safe_max_v3') {
          state.powerCore = true; state.fineUiEco = true; state.compactArc2 = true; state.pruneFonts = false;
        } else if (p === 'stock_visuals') {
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
        state.lastReport = null;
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
      state.lastReport = null;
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
      state.lastReport = null;
      refreshUI();
    });
    el.optCompact.addEventListener('change', () => { state.compactArc2 = el.optCompact.checked; state.lastReport = null; refreshUI(); });
    el.optWave3Lz4.addEventListener('change', () => { state.wave3Lz4All = el.optWave3Lz4.checked; state.lastReport = null; refreshUI(); });
    el.optPruneFonts.addEventListener('change', () => { state.pruneFonts = el.optPruneFonts.checked; state.lastReport = null; refreshUI(); });

    // Quality of Life presets & individual toggles
    el.btnQolBalanced.addEventListener('click', () => {
      state.qolWakeFix = true;
      state.qolAutoSitter = true;
      state.qolDayPass = true;
      state.qolWakeShift = true;
      state.qolNoPenalty = true;
      state.qolAlertVolume = true;
      state.qolTelemetryHud = true;
      state.qolTravelFreeze = true;
      ensureFineUiForQol();
      state.lastReport = null;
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
      state.lastReport = null;
      refreshUI();
    });
    el.optQolWakeFix.addEventListener('change', () => { state.qolWakeFix = el.optQolWakeFix.checked; state.lastReport = null; refreshUI(); });
    el.optQolAutoSitter.addEventListener('change', () => {
      state.qolAutoSitter = el.optQolAutoSitter.checked;
      if (state.qolAutoSitter) ensureFineUiForQol();
      state.lastReport = null;
      refreshUI();
    });
    el.optQolDayPass.addEventListener('change', () => { state.qolDayPass = el.optQolDayPass.checked; state.lastReport = null; refreshUI(); });
    el.optQolWakeShift.addEventListener('change', () => {
      state.qolWakeShift = el.optQolWakeShift.checked;
      if (state.qolWakeShift) ensureFineUiForQol();
      state.lastReport = null;
      refreshUI();
    });
    el.optQolNoPenalty.addEventListener('change', () => { state.qolNoPenalty = el.optQolNoPenalty.checked; state.lastReport = null; refreshUI(); });
    el.optQolAlertVolume.addEventListener('change', () => {
      state.qolAlertVolume = el.optQolAlertVolume.checked;
      if (state.qolAlertVolume) ensureFineUiForQol();
      state.lastReport = null;
      refreshUI();
    });
    el.optQolTelemetryHud.addEventListener('change', () => {
      state.qolTelemetryHud = el.optQolTelemetryHud.checked;
      if (state.qolTelemetryHud) ensureFineUiForQol();
      state.lastReport = null;
      refreshUI();
    });
    el.optQolTravelFreeze.addEventListener('change', () => {
      state.qolTravelFreeze = el.optQolTravelFreeze.checked;
      if (state.qolTravelFreeze) ensureFineUiForQol();
      state.lastReport = null;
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
        state.lastReport = null;
        refreshUI();
      });
    });

    el.btnLangToggleAll.addEventListener('click', () => {
      const allSelected = state.keepLangs.size === ALL_LANGS.length;
      state.keepLangs = new Set(allSelected ? ['EN'] : ALL_LANGS);
      syncLangChips();
      state.lastReport = null;
      refreshUI();
    });

    // Main CTA buttons
    el.btnBuild.addEventListener('click', async () => {
      try {
        const { patchedBytes } = await runPatchBuild();
        await savePatchedRom(patchedBytes, suggestedOutputName());
      } catch (err) {
        setStatus(`Build failed: ${err.message || err}`, 'error');
      }
    });
    el.btnDump.addEventListener('click', () => openUartDialog(false));
    el.openWiringBtn.addEventListener('click', () => openUartDialog(false));
    el.btnFlash.addEventListener('click', () => openUartDialog(true));
    el.btnRefreshPorts.addEventListener('click', refreshNativePorts);
    el.dialogRunDump.addEventListener('click', runUartDump);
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

  function syncLangChips() {
    el.langGrid.querySelectorAll('.lang-chip').forEach((chip) => {
      const keep = state.keepLangs.has(chip.dataset.lang);
      chip.classList.toggle('keep', keep);
      chip.setAttribute('aria-pressed', String(keep));
    });
    const allSelected = state.keepLangs.size === ALL_LANGS.length;
    el.btnLangToggleAll.classList.toggle('active', allSelected);
    el.btnLangToggleAll.setAttribute('aria-pressed', String(allSelected));
  }

  bindEvents();
  syncLangChips();
  refreshUI();
})();
