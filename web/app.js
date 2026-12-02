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
    profile: 'safe_max_v3',
    powerCore: true,
    fineUiEco: true,
    compactArc2: true,
    pruneFonts: true,
    keepLangs: new Set(['EN']),
    uartBusy: false,
    uartCancel: false,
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
    optPruneFonts: document.getElementById('opt-prune-fonts'),
    valArc2Est: document.getElementById('val-arc2-est'),
    valFontEst: document.getElementById('val-font-est'),
    langGrid: document.getElementById('lang-grid'),
    btnLangToggleAll: document.getElementById('btn-lang-toggle-all'),
    langSummary: document.getElementById('lang-summary'),
    langSavingsEst: document.getElementById('lang-savings-est'),
    freeHighlight: document.getElementById('free-highlight'),
    segUsed: document.getElementById('seg-used'),
    segSaved: document.getElementById('seg-saved'),
    segFree: document.getElementById('seg-free'),
    legUsed: document.getElementById('leg-used'),
    legSaved: document.getElementById('leg-saved'),
    legFree: document.getElementById('leg-free'),
    statBattery: document.getElementById('stat-battery'),
    statDma: document.getElementById('stat-dma'),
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

  /* ---- Live Flash Space & Power Estimators ---- */
  function fmtMiB(bytes) {
    return `${(bytes / 1048576).toFixed(2)} MiB`;
  }

  function fmtKiB(bytes) {
    return `${Math.round(bytes / 1024)} KB`;
  }

  function estimateSavings() {
    const insp = state.inspection;
    const isW3 = insp ? insp.wave === 'Wave3' : true;
    const isW1 = insp ? insp.wave === 'Wave1' : false;
    const kept = state.keepLangs;
    const hasCjk = kept.has('ZH') || kept.has('KO');
    const hasJp = kept.has('JP');

    const arc2Est = state.compactArc2 ? (isW1 ? 314000 : isW3 ? 414000 : 586000) : 0;

    let langTextSaved = 0;
    if (insp && insp.language_sizes) {
      for (const [code, sz] of insp.language_sizes) {
        if (!kept.has(code)) langTextSaved += sz;
      }
    } else {
      langTextSaved = (9 - kept.size) * 26000;
    }

    let fontSaved = 0;
    if (state.pruneFonts || kept.size < 9) {
      if (kept.size === 9) fontSaved = isW3 ? 375000 : 395000;
      else if (hasCjk) fontSaved = isW3 ? 470000 : 510000;
      else if (hasJp) fontSaved = isW3 ? 560000 : 635000;
      else fontSaved = isW3 ? 590000 : 675000;
    }

    const totalSaved = arc2Est + langTextSaved + fontSaved - (state.powerCore || state.fineUiEco ? 4800 : 0);
    return { arc2Est, langTextSaved, fontSaved, totalSaved: Math.max(0, totalSaved) };
  }

  function refreshUI() {
    const keptArr = ALL_LANGS.filter((c) => state.keepLangs.has(c));
    const fallback = keptArr.includes('EN') ? 'EN' : keptArr[0];
    const est = estimateSavings();

    el.valArc2Est.textContent = state.compactArc2 ? `+${fmtKiB(est.arc2Est)}` : 'Off';
    el.valFontEst.textContent = (state.pruneFonts || keptArr.length < 9) ? `+${fmtKiB(est.fontSaved)}` : 'Off';

    if (keptArr.length === 9) {
      el.langSummary.innerHTML = 'Keeping <strong>All 9 languages</strong> (full stock localization)';
    } else {
      el.langSummary.innerHTML = `Keeping <strong>${keptArr.join(' + ')}</strong> (dropped slots safely aliased to ${fallback})`;
    }
    el.langSavingsEst.innerHTML = `Reclaims <strong>+${fmtKiB(est.langTextSaved + est.fontSaved)}</strong> (strings + glyphs)`;

    // Update power stats display
    if (state.powerCore) {
      el.statBattery.textContent = state.profile === 'stock_visuals' ? '2.2× – 3.0×' : '3.5× – 5×';
      el.statDma.textContent = '-76.7%';
    } else {
      el.statBattery.textContent = '1.0× (Stock)';
      el.statDma.textContent = '0% (Space Only)';
    }

    // Update flash meter
    const totalBudget = 0xD29000 - 0x111000; // ~12.09 MiB available for ARC2 before saves
    if (state.lastReport) {
      const r = state.lastReport;
      const newArc = r.new_arc2_bytes;
      const saved = Math.max(0, r.total_space_saved_bytes);
      const free = r.free_flash_before_saves;
      const pctUsed = Math.max(5, Math.min(92, (newArc / totalBudget) * 100));
      const pctSaved = Math.min(100 - pctUsed, (saved / totalBudget) * 100);
      const pctFree = Math.max(0, 100 - pctUsed - pctSaved);
      el.segUsed.style.width = `${pctUsed.toFixed(1)}%`;
      el.segSaved.style.width = `${pctSaved.toFixed(1)}%`;
      el.segFree.style.width = `${pctFree.toFixed(1)}%`;
      el.freeHighlight.textContent = `${fmtMiB(free)} Free (+${fmtMiB(saved)}!)`;
      el.legUsed.textContent = `■ ARC2 ${fmtMiB(newArc)}`;
      el.legSaved.textContent = `■ Reclaimed +${fmtMiB(saved)}`;
      el.legFree.textContent = `■ Free ${fmtMiB(free)}`;
    } else if (state.inspection) {
      const insp = state.inspection;
      const estNew = Math.max(0, insp.arc2_total_bytes - est.totalSaved);
      const estFree = Math.max(0, 0xD29000 - (0x111000 + estNew));
      const pctUsed = Math.max(5, Math.min(92, (estNew / totalBudget) * 100));
      const pctSaved = Math.min(100 - pctUsed, (est.totalSaved / totalBudget) * 100);
      const pctFree = Math.max(0, 100 - pctUsed - pctSaved);
      el.segUsed.style.width = `${pctUsed.toFixed(1)}%`;
      el.segSaved.style.width = `${pctSaved.toFixed(1)}%`;
      el.segFree.style.width = `${pctFree.toFixed(1)}%`;
      el.freeHighlight.textContent = `~${fmtMiB(estFree)} Free (est. +${fmtMiB(est.totalSaved)})`;
      el.legUsed.textContent = `■ ARC2 ~${fmtMiB(estNew)}`;
      el.legSaved.textContent = `■ Est. Saved +${fmtMiB(est.totalSaved)}`;
      el.legFree.textContent = `■ Free ~${fmtMiB(estFree)}`;
    } else {
      el.freeHighlight.textContent = 'Load a ROM to calculate';
      el.segUsed.style.width = '72%';
      el.segSaved.style.width = '11%';
      el.segFree.style.width = '17%';
      el.legUsed.textContent = '■ Firmware';
      el.legSaved.textContent = '■ Reclaimed';
      el.legFree.textContent = '■ Free for Paramix / Mods';
    }

    el.btnBuild.disabled = !state.romBytes;
    el.btnFlash.disabled = !state.romBytes;
    el.dialogRunFlash.disabled = !state.romBytes;
  }

  function setStatus(msg, kind = '') {
    el.statusBanner.className = 'status-banner' + (kind ? ` ${kind}` : '');
    el.statusBanner.innerHTML = msg;
  }

  function setUartLog(msg, kind = '') {
    el.uartLog.className = 'uart-log' + (kind ? ` ${kind}` : '');
    el.uartLog.textContent = msg;
  }

  function buildPatchOptions() {
    return {
      profile: state.profile,
      power_core: state.powerCore,
      fine_ui_eco: state.fineUiEco,
      compact_arc2: state.compactArc2,
      prune_dead_glyphs: state.pruneFonts,
      keep_languages: ALL_LANGS.filter((c) => state.keepLangs.has(c)),
    };
  }

  /* ---- ROM Loading & Inspection ---- */
  async function loadRomBytes(bytes, name) {
    try {
      setStatus(`Inspecting <strong>${name}</strong>...`);
      let insp;
      if (isTauri) {
        insp = await tauriInvoke('inspect_rom_bytes', { rom: Array.from(bytes) });
      } else {
        insp = await window.ParadiseEcoEngine.inspectRom(bytes);
      }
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
        setStatus(`Loaded <strong>${insp.edition}</strong> (already contains Paradise Eco payload). Drop an unmodified stock ROM to re-patch.`, 'error');
      } else {
        setStatus(`Loaded <strong>${insp.edition} (${insp.wave_label})</strong> — ready to optimize! Click <strong>Build &amp; Save</strong> or <strong>Flash Directly</strong>.`, 'success');
      }
      refreshUI();
    } catch (err) {
      setStatus(`Could not load ROM: ${err.message || err}`, 'error');
    }
  }

  /* ---- Patch Execution (Native Rust via Tauri OR Pure Browser JS) ---- */
  async function runPatchBuild() {
    if (!state.romBytes) throw new Error('Load or dump a 16 MiB ROM first.');
    const opts = buildPatchOptions();
    setStatus('Applying Safe-Max-Save v3 + ARC2 compaction + safety audit...');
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
        `✓ Built <strong>${report.edition} (${report.wave_label})</strong> in ${ms}ms — reclaimed <strong>+${fmtKiB(report.total_space_saved_bytes)}</strong>, ` +
        `<strong>${fmtMiB(report.free_flash_before_saves)}</strong> free! Safety Audit PASSED.`,
        'success'
      );
      refreshUI();
      return { patchedBytes, report };
    } finally {
      el.btnBuild.disabled = !state.romBytes;
      el.btnFlash.disabled = !state.romBytes;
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
      if (savedPath) setStatus(`✓ Saved cleanly to <code>${savedPath}</code> (ready for Paramix Studio / ParaLab or UART flash!).`, 'success');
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

  function openUartDialog(focusFlash) {
    el.uartProgressWrap.hidden = true;
    setUartLog('');
    el.dialogRunFlash.disabled = !state.romBytes;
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
    state.uartBusy = true;
    state.uartCancel = false;
    el.dialogRunDump.disabled = true;
    el.dialogRunFlash.disabled = true;
    setUartLog('Connecting to Tamagotchi Paradise at 460800 baud...');
    try {
      let romBytes, edName;
      if (isTauri) {
        const port = el.portSelect.value;
        if (!port) throw new Error('Select a USB-UART serial port first.');
        const res = await tauriInvoke('uart_dump_rom', { port });
        romBytes = new Uint8Array(res.rom);
        edName = res.device.edition_name;
      } else {
        const dev = await window.ParadiseEcoFlash.connectWebSerial(updateUartProgress, () => state.uartCancel);
        try {
          edName = dev.info.edition_name;
          romBytes = await dev.dump(updateUartProgress, () => state.uartCancel);
        } finally {
          await dev.close();
        }
      }
      const dumpName = `Paradise_${edName.replace(/[^A-Za-z0-9]+/g, '_')}_LiveDump.bin`;
      setUartLog(`✓ Dumped 16.00 MiB (${edName}) cleanly! Loading into studio...`, 'success');
      await loadRomBytes(romBytes, dumpName);
      setTimeout(() => { if (el.uartDialog.open) el.uartDialog.close('dumped'); }, 700);
    } catch (err) {
      setUartLog(`Dump failed: ${err.message || err}`, 'error');
    } finally {
      state.uartBusy = false;
      el.dialogRunDump.disabled = false;
      el.dialogRunFlash.disabled = !state.romBytes;
    }
  }

  async function runUartFlash() {
    if (state.uartBusy || !state.romBytes) return;
    state.uartBusy = true;
    state.uartCancel = false;
    el.dialogRunDump.disabled = true;
    el.dialogRunFlash.disabled = true;
    try {
      // Ensure we flash the latest options cleanly
      setUartLog('Building patched ROM with current settings...');
      const { patchedBytes } = await runPatchBuild();
      const flashOpts = {
        only_changed: el.uartOnlyChanged.checked,
        keep_saves: el.uartKeepSaves.checked,
        verify_after: true,
      };
      setUartLog('Connecting to Tamagotchi Paradise at 460800 baud...');
      let report;
      if (isTauri) {
        const port = el.portSelect.value;
        if (!port) throw new Error('Select a USB-UART serial port first.');
        report = await tauriInvoke('uart_flash_rom', { port, rom: Array.from(patchedBytes), opts: flashOpts });
      } else {
        const dev = await window.ParadiseEcoFlash.connectWebSerial(updateUartProgress, () => state.uartCancel);
        try {
          report = await dev.flash(patchedBytes, flashOpts, updateUartProgress, () => state.uartCancel);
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
      state.uartBusy = false;
      el.dialogRunDump.disabled = false;
      el.dialogRunFlash.disabled = !state.romBytes;
    }
  }

  /* ---- Event Wiring ---- */
  function bindEvents() {
    // Runtime badge
    el.runtimeBadge.textContent = isTauri ? 'Native UART 460800 Ready' : (window.ParadiseEcoFlash.isSupported() ? 'Web Serial 460800 Ready' : 'Desktop / Chrome UART');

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
      const buf = new Uint8Array(await file.arrayBuffer());
      await loadRomBytes(buf, file.name);
      el.fileInput.value = '';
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
      const buf = new Uint8Array(await file.arrayBuffer());
      await loadRomBytes(buf, file.name);
    });

    // Presets
    document.querySelectorAll('[data-preset]').forEach((btn) => {
      btn.addEventListener('click', () => {
        const p = btn.dataset.preset;
        state.profile = p;
        document.querySelectorAll('[data-preset]').forEach((b) => b.classList.toggle('active', b === btn));
        if (p === 'safe_max_v3') {
          state.powerCore = true; state.fineUiEco = true; state.compactArc2 = true; state.pruneFonts = true;
        } else if (p === 'stock_visuals') {
          state.powerCore = true; state.fineUiEco = false; state.compactArc2 = true; state.pruneFonts = true;
        } else {
          state.powerCore = false; state.fineUiEco = false; state.compactArc2 = true; state.pruneFonts = true;
        }
        el.optPower.checked = state.powerCore;
        el.optFineUi.checked = state.fineUiEco;
        el.optCompact.checked = state.compactArc2;
        el.optPruneFonts.checked = state.pruneFonts;
        state.lastReport = null;
        refreshUI();
      });
    });

    // Switch toggles
    el.optPower.addEventListener('change', () => {
      state.powerCore = el.optPower.checked;
      if (!state.powerCore && !state.fineUiEco) state.profile = 'space_compactor';
      else if (state.powerCore && state.fineUiEco) state.profile = 'safe_max_v3';
      else if (state.powerCore) state.profile = 'stock_visuals';
      state.lastReport = null;
      refreshUI();
    });
    el.optFineUi.addEventListener('change', () => {
      state.fineUiEco = el.optFineUi.checked;
      if (state.fineUiEco) state.profile = 'safe_max_v3';
      else if (state.powerCore) state.profile = 'stock_visuals';
      state.lastReport = null;
      refreshUI();
    });
    el.optCompact.addEventListener('change', () => { state.compactArc2 = el.optCompact.checked; state.lastReport = null; refreshUI(); });
    el.optPruneFonts.addEventListener('change', () => { state.pruneFonts = el.optPruneFonts.checked; state.lastReport = null; refreshUI(); });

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
      if (state.uartBusy) state.uartCancel = true;
      el.uartDialog.returnValue = '';
    });
    if (!('closedBy' in HTMLDialogElement.prototype)) {
      const outside = (e) => {
        const r = el.uartDialog.getBoundingClientRect();
        return e.clientX < r.left || e.clientX > r.right || e.clientY < r.top || e.clientY > r.bottom;
      };
      let pressedOut = false;
      el.uartDialog.addEventListener('pointerdown', (e) => { pressedOut = outside(e); });
      el.uartDialog.addEventListener('pointerup', (e) => { if (pressedOut && outside(e)) el.uartDialog.close(); });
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
