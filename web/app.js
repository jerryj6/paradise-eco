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
    liveBackups: new Map(), // unit_fingerprint -> { bytes, sha256, filename, edition_name, unit_fingerprint, savedToDisk }
    lastPatchedBytes: null,
    lastReport: null,
    profile: 'space_compactor',
    powerCore: false,
    fineUiEco: false,
    compactArc2: false,
    wave3Lz4All: false,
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

  function optionsFingerprint(opts) {
    return JSON.stringify({
      profile: opts.profile,
      power_core: Boolean(opts.power_core),
      fine_ui_eco: Boolean(opts.fine_ui_eco),
      compact_arc2: Boolean(opts.compact_arc2),
      wave3_lz4_all_sprites: Boolean(opts.wave3_lz4_all_sprites),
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
    });
  }

  function invalidateBuildAndPreflight() {
    state.builtArtifact = null;
    state.preflightPlan = null;
    state.lastPatchedBytes = null;
    state.lastReport = null;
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
      p.sectors_to_write > 0 && matchesArtifact &&
      p.only_changed === el.uartOnlyChanged.checked &&
      p.backup_sha256 &&
      bk &&
      bk.savedToDisk === true &&
      bk.sha256 === p.backup_sha256
    );
  }

  function renderResolvedOptionsSummary(opts) {
    const onOff = (b) => (b ? 'ON' : 'OFF');
    const srcLine = state.inspection
      ? `Source:  ${state.romName} (${state.inspection.edition} · ${state.inspection.wave_label} · sha256 ${state.inspection.sha256.slice(0, 12)}…)`
      : 'Source:  No ROM loaded';
    const LOSSY_NAMES = { off: 'Lossless', hifi: 'Hi-Fi (32 dB)', balanced: 'Balanced (28 dB)', extreme: 'Max Cram (26 dB)' };
    const charComp = !opts.compact_arc2
      ? 'No archive compression'
      : `${opts.wave3_lz4_all_sprites ? 'Solo Max LZ4 (incl. eyes)' : 'Connection Fidelity (stock char blobs)'} · Quant=${LOSSY_NAMES[opts.lossy_preset || 'off'] || 'Lossless'}`;
    const qolLine = state.inspection?.wave === 'MyLab'
      ? 'QoL:     N/A (MyLab)'
      : `QoL:     WakeFix=${onOff(opts.qol_wake_catchup_fix)} · AutoSitter=${onOff(opts.qol_auto_sitter)} · DayPass=${onOff(opts.qol_sitter_day_pass)} · SleepIn=${onOff(opts.qol_wake_shift)}\n` +
        `         NoSitterPenalty=${onOff(opts.qol_no_sitter_penalty)} · AlertVol=${onOff(opts.qol_alert_volume)} · HUD=${onOff(opts.qol_telemetry_hud)} · Freeze=${onOff(opts.qol_travel_freeze)}`;
    const lockOk = hasValidBuiltArtifact();
    const outLine = lockOk
      ? `Output:  sha256 ${state.builtArtifact.outputSha256}`
      : 'Output:  Pending build (settings bound at build time)';
    el.resolvedSummary.textContent =
      `${srcLine}\n` +
      `Engine:  PowerCore=${onOff(opts.power_core)} (96 MHz PLL) · FineUI/ECO=${onOff(opts.fine_ui_eco)} · Profile=${opts.profile}\n` +
      `Assets:  ${charComp} · FontPrune=${onOff(opts.prune_dead_glyphs)} · Langs=${opts.keep_languages.join(',')}\n` +
      `${qolLine}\n` +
      `${outLine}`;
    el.buildLockBadge.textContent = lockOk ? `Locked ${state.builtArtifact.outputSha256.slice(0, 8)}` : 'Not built';
    el.buildLockBadge.className = 'resolved-lock' + (lockOk ? '' : ' stale');
  }

  function currentUnitBackup() {
    const fp = state.preflightPlan?.unit_fingerprint || state.romUnitFingerprint;
    return fp ? (state.liveBackups.get(fp) || null) : null;
  }

  function updateUartStepper() {
    if (!el.uartStepper) return;
    const canFlash = canFlashInStudio();
    el.uartStepper.hidden = !canFlash;
    if (!canFlash) return;
    const plan = state.preflightPlan;
    const bk = currentUnitBackup();
    const s1Done = Boolean(plan);
    const s2Done = Boolean(plan && (plan.sectors_to_write === 0 || (bk && bk.savedToDisk && bk.sha256 === plan.backup_sha256)));
    const setCls = (node, stateName) => {
      if (!node) return;
      node.classList.toggle('done', stateName === 'done');
      node.classList.toggle('active', stateName === 'active');
    };
    setCls(el.step1, s1Done ? 'done' : 'active');
    setCls(el.step2, s2Done ? 'done' : (s1Done ? 'active' : ''));
    setCls(el.step3, s2Done && plan.sectors_to_write > 0 ? 'active' : (s2Done ? 'done' : ''));
  }

  function renderPreflightBox() {
    const plan = state.preflightPlan;
    const backup = currentUnitBackup();
    const needsVerify = Boolean(plan?.sectors_to_write && !isTauri && !(backup?.savedToDisk && backup?.sha256 === plan.backup_sha256));
    document.getElementById('verify-row').hidden = !needsVerify;
    el.btnDownloadBackup.hidden = !backup;
    updateUartStepper();
    if (!plan) {
      if (backup) {
        const diskLabel = backup.savedToDisk ? 'Saved & verified on disk' : 'Captured in session';
        el.uartPreflightBox.hidden = false;
        el.uartPreflightDetails.textContent =
          `Session Backup:    ${backup.filename} (${diskLabel})\n` +
          `Backup SHA-256:    ${backup.sha256}\n` +
          `Next Step:         Click "1. Preflight & Backup" to inspect live flash & compute exact delta sectors.`;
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
      ? 'Verified on disk ✓'
      : 'Awaiting Step 2 file confirmation';
    const bkMode = plan.reused_backup ? ' (CRC-matched session backup, skipped re-dump)' : '';
    el.uartPreflightBox.hidden = false;
    el.uartPreflightDetails.textContent =
      `Live Device:       ${plan.device.edition_name} (Wave ${plan.device.wave}, JEDEC 0x${(plan.device.jedec_id >>> 0).toString(16).toUpperCase()}, 16 MiB @ ${Number(plan.device.baud_rate).toLocaleString()} baud)\n` +
      `Target SHA-256:    ${plan.image_sha256}\n` +
      `Backup SHA-256:    ${plan.backup_sha256}${bkMode}\n` +
      `Protected Before:  Boot/PRAM ${plan.protected_before.boot_pram_sha256.slice(0, 16)}… | DPD ${plan.protected_before.dpd_sha256.slice(0, 16)}… | Saves ${plan.protected_before.saves_sha256.slice(0, 16)}…\n` +
      `Write Plan:        ${plan.sectors_to_write} writable sector(s), ${plan.sectors_skipped} skipped, ${plan.protected_scheduled} protected scheduled\n` +
      `Backup file:       ${bkStatus}\n` +
      (plan.order ? `Changes:           ${plan.order.filter(off => off < 0x110000).length} code sectors, ${plan.order.filter(off => off >= 0x111000).length} asset sectors\n` : '') +
      `Target Ranges:     ${ranges}`;
  }

  function refreshImpactStats(opts) {
    // v1.6 retains stock 96 MHz PLL clock (12 MHz IHRC disabled until verified on silicon).
    el.statPower.textContent = opts.power_core ? 'WFI + ADC' : 'Off';
    el.statPowerDetail.textContent = opts.power_core ? '96 MHz stock clock' : 'Stock clock';
    el.statPower.title = opts.power_core
      ? 'Adaptive WFI sleep, 93.3% SAR ADC hardware gating, and ST7735S IDMON on stock 96 MHz clock.'
      : 'Stock power behavior retained in this build.';

    const oneStripSavings = 100 * (1 - 1 / 32);
    el.statDma.textContent = opts.power_core ? `${oneStripSavings.toFixed(1)}%` : 'Off';
    el.statDmaDetail.textContent = opts.power_core ? 'One strip vs. full' : 'Full frames';
    el.statDma.title = opts.power_core
      ? 'One changed strip sends 1/32 of a full frame. Savings depend on how many rows the update covers.'
      : 'The stock LCD path sends full frames.';
  }

  function refreshUI() {
    maxButton.disabled = state.inspection?.wave === 'MyLab';
    const max = !maxButton.disabled && state.powerCore && state.fineUiEco &&
      !state.compactArc2 && !state.pruneFonts && state.keepLangs.size === ALL_LANGS.length && maxFlags.every(key => state[key]);
    maxButton.setAttribute('aria-pressed', String(max));
    maxButton.textContent = max ? '✓ Max Mods' : 'Max Mods';
    const keptArr = ALL_LANGS.filter((c) => state.keepLangs.has(c));
    const fallback = keptArr.includes('EN') ? 'EN' : keptArr[0];
    const opts = buildPatchOptions();

    if (keptArr.length === 9) {
      el.langSummary.innerHTML = 'Preserving <strong>all 9 existing language slots</strong>';
    } else {
      el.langSummary.innerHTML = `Keeping <strong>${keptArr.join(' + ')}</strong> (dropped slots safely aliased to ${fallback})`;
    }

    refreshImpactStats(opts);
    const isMylab = state.inspection?.wave === 'MyLab';
    el.optFineUi.disabled = !state.powerCore;
    el.optWave3Lz4.disabled = !state.compactArc2;
    el.rowWave3Lz4.classList.toggle('disabled', !state.compactArc2);
    if (el.rowLossyPreset) el.rowLossyPreset.classList.toggle('disabled', !state.compactArc2);
    if (el.lossySeg) {
      el.lossySeg.querySelectorAll('[data-lossy]').forEach((b) => {
        const active = b.dataset.lossy === state.lossyPreset;
        b.classList.toggle('active', active);
        b.setAttribute('aria-pressed', String(active));
        b.disabled = !state.compactArc2;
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
      if (el.valLossyEst) {
        const estLossy = state.compactArc2 ? (state.lossyPreset === 'hifi' ? 641748 : (state.lossyPreset === 'balanced' ? 1105120 : (state.lossyPreset === 'extreme' ? 1419976 : 0))) : 0;
        el.valLossyEst.textContent = estLossy > 0 ? `~+${fmtSizeCompact(estLossy)}` : 'Off';
      }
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
    renderResolvedOptionsSummary(opts);
    renderPreflightBox();
    el.btnBuild.disabled = !state.romBytes || state.buildError || Boolean(state.inspection?.already_patched);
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
    return {
      profile: state.profile,
      power_core: state.powerCore,
      fine_ui_eco: state.fineUiEco,
      compact_arc2: state.compactArc2,
      wave3_lz4_all_sprites: state.wave3Lz4All,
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

  function resetDropzoneUi() {
    el.dropzone.classList.remove('loaded');
    el.romName.textContent = 'Drop 16 MiB Paradise .bin here (or click to browse)';
    el.romMeta.textContent = 'Supports Land, Water, Sky, Jade Forest, Tropical, Glacier, Neon Planets & MyLab';
    el.waveTag.textContent = 'READY';
    el.waveTag.classList.remove('ok');
  }

  /* ---- ROM Loading & Inspection ---- */
  async function loadRomBytes(readBytes, name) {
    if (state.uartBusy && typeof readBytes === 'function') return;
    const token = ++state.analyzerToken;
    state.romBytes = null;
    state.romName = '';
    state.romUnitFingerprint = null;
    state.inspection = null;
    invalidateBuildAndPreflight();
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
      state.spaceAnalyzer = window.ParadiseEcoEngine.createSpaceAnalyzer(bytes);
      state.romBytes = bytes;
      state.romName = name;
      state.romUnitFingerprint = unitFp;
      state.inspection = insp;
      invalidateBuildAndPreflight();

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
      state.romBytes = null;
      state.romName = '';
      state.romUnitFingerprint = null;
      state.inspection = null;
      invalidateBuildAndPreflight();
      resetDropzoneUi();
      refreshUI();
      setStatus(`Could not load ROM: ${err.message || err}`, 'error');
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
    setStatus('Building and checking the ROM…');
    el.btnBuild.disabled = true;
    el.btnFlash.disabled = true;

    try {
      const t0 = performance.now();
      let patchedBytes, report;
      if (isTauri) {
        const res = await tauriInvoke('patch_rom_bytes', { rom: Array.from(romSnapshot), opts });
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
      const ms = Math.round(performance.now() - t0);
      state.builtArtifact = {
        inputSha256: inputSha,
        optionsFingerprint: fp,
        outputSha256: report.output_sha256,
        patchedBytes,
        report,
      };
      state.preflightPlan = null;
      state.lastPatchedBytes = patchedBytes;
      state.lastReport = report;
      setStatus(
        `Built ${report.edition} (${report.wave_label}) in ${ms} ms · SHA-256 ${report.output_sha256.slice(0, 16)}… · ${fmtMiB(report.free_flash_before_saves)} free before saves.`,
        'success'
      );
      refreshUI();
      return { patchedBytes, report };
    } finally {
      el.btnBuild.disabled = !state.romBytes || state.buildError || Boolean(state.inspection?.already_patched);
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
      setStatus(`Saved to ${savedPath}.`, 'success');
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
        setUartLog('Web Serial is unavailable in this browser. Use Chrome/Edge or the native Paradise Eco desktop app.', 'error');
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
    const stamp = new Date().toISOString().replace(/[:.]/g, '-').slice(0, 19);
    const filename = `Paradise_${edName.replace(/[^A-Za-z0-9]+/g, '_')}_PreFlashBackup_${stamp}.bin`;
    const entry = { bytes, sha256: fullSha, filename, edition_name: edName, unit_fingerprint: fp, savedToDisk: Boolean(savedToDisk) };
    state.liveBackups.set(fp, entry);
    return entry;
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
        const port = await window.ParadiseEcoFlash.requestWebSerialPort();
        state.selectedSerialPort = port;
        let dev;
        try {
          dev = await window.ParadiseEcoFlash.connectWebSerial(updateUartProgress, undefined, port);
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
      setUartLog(`✓ Dumped 16.00 MiB (${edName}, SHA-256 ${bk.sha256.slice(0, 16)}…) cleanly! Loading into studio...`, 'success');
      await loadRomBytes(romBytes, bk.filename);
      if (el.uartDialog.open) el.uartDialog.close('dumped');
    } catch (err) {
      setUartLog(`Dump failed: ${err.message || err}`, 'error');
    } finally {
      setUartBusy(false);
    }
  }

  async function runUartPreflight() {
    if (state.uartBusy || !canFlashInStudio()) return;
    setUartBusy(true);
    try {
      if (!hasValidBuiltArtifact()) {
        setUartLog('Building & locking candidate image for current settings...');
        await runPatchBuild();
      }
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
        setUartLog('Running preflight, verifying Boot/PRAM/DPD, and capturing mandatory live backup if needed...');
        const res = await tauriInvoke('uart_preflight_rom', {
          port,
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
        const port = state.selectedSerialPort || await window.ParadiseEcoFlash.requestWebSerialPort();
        state.selectedSerialPort = port;
        setUartLog('Connecting to Paradise for Preflight & Mandatory Pre-Flash Backup...');
        let dev;
        try {
          dev = await window.ParadiseEcoFlash.connectWebSerial(updateUartProgress, undefined, port);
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
        setUartLog('Saving mandatory 16 MiB pre-flash backup to disk before unlocking Flash...');
        const savedOk = await savePatchedRom(unitBk.bytes, unitBk.filename);
        if (!savedOk) {
          throw new Error('Pre-flash backup save was cancelled. Backup must be saved to disk before flashing.');
        }
        unitBk.savedToDisk = isTauri;
      }

      state.preflightPlan = plan;
      renderPreflightBox();
      if (plan.sectors_to_write === 0) {
        setUartLog('No sectors changed — device already matches this build. No flash needed.', 'success');
        return;
      }
      if (unitBk.savedToDisk) {
        setUartLog(`Preflight complete (${plan.sectors_to_write} sector(s) to write @ ${Number(plan.device.baud_rate).toLocaleString()} baud). Ready for Step 3: Flash Verified Plan.`, 'success');
      } else {
        setUartLog(`Preflight complete (${plan.sectors_to_write} sector(s) to write @ ${Number(plan.device.baud_rate).toLocaleString()} baud). Step 2: select the downloaded PreFlashBackup_*.bin file above to unlock Flash.`);
      }
    } catch (err) {
      state.preflightPlan = null;
      renderPreflightBox();
      setUartLog(`Preflight failed (nothing written): ${err.message || err}`, 'error');
    } finally {
      setUartBusy(false);
    }
  }

  async function runUartFlash() {
    if (state.uartBusy || !canFlashInStudio()) return;
    if (!hasValidPreflightForCurrentBuild()) {
      setUartLog('Preflight plan is missing or stale (settings/input changed). Run "1. Preflight & Backup" first.', 'error');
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
          port,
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
          dev = await window.ParadiseEcoFlash.connectWebSerial(updateUartProgress, undefined, port);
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
      const summary =
        `✓ WRITE VERIFIED on ${report.device.edition_name} in ${secs}s @ ${Number(report.device.baud_rate).toLocaleString()} baud ` +
        `(${report.sectors_written} written & read back byte-identical, ${report.verified_blocks} 64KB blocks CRC-verified; ` +
        `Boot/PRAM, DPD & Saves 0xD29000–0xFFFFFF pre/post SHA-256 hashes MATCHED). ` +
        'Hold C on your Paradise (or power-cycle) and choose CONTINUE to confirm boot and save load.';
      setUartLog(summary, 'success');
      setStatus(summary, 'success');
      // Invalidate old preflight plan after write completes so any future write re-preflights live flash
      state.preflightPlan = null;
      renderPreflightBox();
    } catch (err) {
      // Never auto-power-cycle or auto-retry; retain pre-flash backup for recovery
      state.preflightPlan = null;
      renderPreflightBox();
      setUartLog(
        `Flash halted: ${err.message || err} — Do NOT blindly retry or reset. Keep device powered on; pre-flash backup remains retained above.`,
        'error'
      );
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
    if (isTauri) el.dialogRunFlash.textContent = '2. Flash Verified Plan';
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

    maxButton.addEventListener('click', () => {
      state.profile = 'safe_max_v3';
      state.powerCore = el.optPower.checked = true;
      state.fineUiEco = el.optFineUi.checked = true;
      state.compactArc2 = el.optCompact.checked = false;
      state.wave3Lz4All = el.optWave3Lz4.checked = false;
      state.lossyPreset = 'off';
      state.pruneFonts = el.optPruneFonts.checked = false;
      state.keepLangs = new Set(ALL_LANGS);
      for (const key of maxFlags) state[key] = true;
      document.querySelectorAll('[data-preset]').forEach(b => b.classList.remove('active'));
      syncLangChips();
      invalidateBuildAndPreflight();
      refreshUI();
      if (!state.buildError && !state.inspection?.already_patched)
        setStatus('Max Mods selected. The current archive will be preserved. Review the options before building.');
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
          throw new Error('File does not match the live backup. Select the original backup download.');
        if (state.preflightPlan !== plan) throw new Error('Run preflight again.');
        bk.savedToDisk = true;
        bk.diskFile = file;
        setUartLog('Backup verified. Review the sector plan before flashing.', 'success');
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
        const savedOk = await savePatchedRom(bk.bytes, bk.filename);
        if (savedOk && isTauri) bk.savedToDisk = true;
        renderPreflightBox();
      }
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
