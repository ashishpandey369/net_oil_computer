// Net Oil Computer (NOC) Live SCADA Dashboard & 3.5" TFT Mirror
(() => {
  const modbus = new ModbusRtuSerial();
  let demoMode = true;
  const trendHistory = [];
  const csvLog = [];
  let latestData = null;

  // Virtual 3.5" ILI9488 TFT screen state (mirrors src/ui/ui_manager.cpp)
  const tftState = {
    screen: 0, // 0=DASHBOARD, 1=I/O & SIM, 2=SETTINGS, 3=LOGS
    selectedRow: 0,
    unlocked: false,
    pinEntry: '',
    pinHover: 0,
    configPin: '1234',
    spareRelay: false,
    oilDensRef: 850.0,
    waterDensRef: 1000.0,
    oilAlpha: 0.00080,
    hiWcPct: 50.0,
    gasTol: 15.0,
    pulseVol: 0.10,
    events: []
  };

  const demoTotals = {
    gross: 21.09,
    netOil: 14.82,
    water: 6.27,
    shiftOil: 4.15,
    shiftWater: 1.76,
    pulses: 148,
    pollOk: 0,
    pollErr: 0
  };

  const els = {
    connectBtn: document.getElementById('connectBtn'),
    demoBtn: document.getElementById('demoBtn'),
    csvBtn: document.getElementById('csvBtn'),
    connStatus: document.getElementById('connStatus'),
    slaveId: document.getElementById('slaveIdInput'),
    baudSelect: document.getElementById('baudSelect'),
    demoPanel: document.getElementById('demoPanel'),
    simFlow: document.getElementById('simFlow'),
    simDens: document.getElementById('simDens'),
    simTemp: document.getElementById('simTemp'),
    lblDemoFlow: document.getElementById('lblDemoFlow'),
    lblDemoDens: document.getElementById('lblDemoDens'),
    lblDemoTemp: document.getElementById('lblDemoTemp'),
    trendCanvas: document.getElementById('trendCanvas'),
    tftCanvas: document.getElementById('tftCanvas'),
    regTableBody: document.getElementById('regTableBody')
  };

  // --- Process Math (Demo Mode matches src/core/noc_math.cpp) ---
  function computeDemoTelemetry() {
    const massFlowKgH = parseFloat(els.simFlow.value);
    const density = parseFloat(els.simDens.value);
    const temp = parseFloat(els.simTemp.value);

    els.lblDemoFlow.textContent = `${Math.round(massFlowKgH).toLocaleString()} kg/h`;
    els.lblDemoDens.textContent = `${density.toFixed(1)} kg/m³`;
    els.lblDemoTemp.textContent = `${temp.toFixed(1)} °C`;

    const dT = temp - 15.0;
    const compOil = tftState.oilDensRef * (1 - tftState.oilAlpha * dT);
    const compWater = tftState.waterDensRef * (1 - 0.00021 * dT);
    const vcf = Math.exp(-tftState.oilAlpha * dT * (1 + 0.8 * tftState.oilAlpha * dT));

    const grossFlow = density > 100 ? (massFlowKgH / density) : 0;
    const wcFrac = Math.min(1, Math.max(0, (density - compOil) / (compWater - compOil)));
    const waterCut = wcFrac * 100;
    const netOilFlow = grossFlow * (1 - wcFrac) * vcf;
    const waterFlow = grossFlow * wcFrac;

    const dtHours = 1 / 3600;
    demoTotals.gross += grossFlow * dtHours;
    demoTotals.netOil += netOilFlow * dtHours;
    demoTotals.water += waterFlow * dtHours;
    demoTotals.shiftOil += netOilFlow * dtHours;
    demoTotals.shiftWater += waterFlow * dtHours;
    demoTotals.pollOk++;

    // Compliance #19..#21: CH1=Gross Crude Flow, CH2=Net Oil Flow, CH3=Water Cut %, CH4=Mixture Density
    const ao = [
      4 + Math.min(1, Math.max(0, grossFlow / 100)) * 16,
      4 + Math.min(1, Math.max(0, netOilFlow / 100)) * 16,
      4 + Math.min(1, Math.max(0, waterCut / 100)) * 16,
      4 + Math.min(1, Math.max(0, (density - 750) / 300)) * 16
    ];

    const hiWc = waterCut >= tftState.hiWcPct;
    const entrainedGas = massFlowKgH > 10 && density < (compOil - tftState.gasTol);
    const unreliable = entrainedGas;
    const faultMask = (hiWc ? 0x02 : 0) | 0x80 | (entrainedGas ? 0x100 : 0) | (unreliable ? 0x200 : 0);
    const relayMask = ((entrainedGas || unreliable) ? 0x01 : 0x00) | (hiWc ? 0x02 : 0x00) | (tftState.spareRelay ? 0x08 : 0x00);

    return {
      grossFlow, massFlowKgH, netOilFlow, waterFlow, waterCut, density, temp,
      dryOilRef: tftState.oilDensRef, waterRef: tftState.waterDensRef,
      compOil, compWater, vcf,
      totGross: demoTotals.gross,
      totNetOil: demoTotals.netOil,
      totWater: demoTotals.water,
      shiftOil: demoTotals.shiftOil,
      shiftWater: demoTotals.shiftWater,
      ao, faultMask, relayMask,
      inputMode: 1, flowInputType: 1, meterOnline: 1, dataAge: 0, hwHealth: 0x0F,
      unixTime: Math.floor(Date.now() / 1000),
      pulses: demoTotals.pulses, pollOk: demoTotals.pollOk, pollErr: demoTotals.pollErr
    };
  }

  function decodeModbusRegs(regs) {
    const f = (r) => ModbusRtuSerial.decodeFloat32ABCD(regs, r);
    const u32 = (r) => ModbusRtuSerial.decodeUint32(regs, r);
    return {
      grossFlow: f(0), netOilFlow: f(2), waterFlow: f(4), waterCut: f(6),
      density: f(8), temp: f(10), compOil: f(12), compWater: f(14), vcf: f(16),
      totGross: f(18), totNetOil: f(20), totWater: f(22),
      shiftOil: f(24), shiftWater: f(26),
      ao: [f(28), f(30), f(32), f(34)],
      faultMask: regs[36], relayMask: regs[37], inputMode: regs[38],
      meterOnline: regs[39], dataAge: regs[40], hwHealth: regs[41],
      unixTime: u32(42), pulses: u32(44), pollOk: u32(46), pollErr: u32(48),
      dryOilRef: regs.length >= 58 ? f(50) : 850.0,
      waterRef: regs.length >= 58 ? f(52) : 1000.0,
      massFlowKgH: regs.length >= 58 ? f(54) : f(0) * f(8),
      flowInputType: regs.length >= 58 ? regs[56] : 1
    };
  }

  // --- 3.5" ILI9488 TFT Screen Mirror Renderer (mirrors src/ui/ui_manager.cpp) ---
  function drawTftMirror(d) {
    if (!d) return;
    const ctx = els.tftCanvas.getContext('2d');
    const C = {
      BG: '#0B121E', PANEL: '#132033', PANEL_HI: '#1D304A', BORDER: '#2B4366',
      TEXT: '#F1F5F9', MUTED: '#8BA3C7', CYAN: '#22D3EE', GREEN: '#22C55E',
      AMBER: '#F59E0B', RED: '#EF4444', BLUE: '#3B82F6', HDR: '#0F1B2D',
      BAR: '#0A111C', OK_BG: '#113624', OFF: '#1E293B'
    };

    const rRect = (x, y, w, h, r, fill, stroke) => {
      ctx.beginPath(); ctx.roundRect(x, y, w, h, r);
      if (fill) { ctx.fillStyle = fill; ctx.fill(); }
      if (stroke) { ctx.strokeStyle = stroke; ctx.lineWidth = 1; ctx.stroke(); }
    };
    const txt = (s, x, y, col, sz, align = 'left', base = 'top', bold = false) => {
      ctx.fillStyle = col;
      ctx.font = `${bold ? '700' : '500'} ${sz}px ui-monospace, SFMono-Regular, Menlo, Consolas, monospace`;
      ctx.textAlign = align; ctx.textBaseline = base;
      ctx.fillText(s, x, y);
    };

    ctx.fillStyle = C.BG; ctx.fillRect(0, 0, 480, 320);

    // Header
    ctx.fillStyle = C.HDR; ctx.fillRect(0, 0, 480, 28);
    ctx.strokeStyle = C.BORDER; ctx.beginPath(); ctx.moveTo(0, 28.5); ctx.lineTo(480, 28.5); ctx.stroke();
    txt('NOC', 8, 14, C.CYAN, 13, 'left', 'middle', true);

    const linkCol = d.inputMode === 1 ? C.BLUE : (d.meterOnline ? C.GREEN : C.RED);
    const linkTxt = d.inputMode === 1 ? 'SIMULATOR' : (d.meterOnline ? 'METER OK' : 'COMM LOSS');
    rRect(48, 4, 88, 20, 4, linkCol, null);
    txt(linkTxt, 92, 14, C.BG, 10, 'center', 'middle', true);

    const actFaults = d.faultMask & ~0x80;
    if (actFaults === 0) {
      rRect(142, 4, 128, 20, 4, C.OK_BG, C.GREEN);
      txt('SYS NORMAL', 206, 14, C.GREEN, 10, 'center', 'middle', true);
    } else {
      rRect(142, 4, 128, 20, 4, C.RED, null);
      const lbl = (actFaults & 0x01) ? 'FAULT: COMM'
                : (actFaults & 0x100) ? 'ALARM: GAS/UNREL'
                : (actFaults & 0x02) ? 'ALARM: HI-WC' : 'FAULT ACTIVE';
      txt(lbl, 206, 14, C.TEXT, 10, 'center', 'middle', true);
    }

    const hhmmss = new Date(d.unixTime * 1000).toTimeString().slice(0, 8);
    txt(`${hhmmss} | ${d.dataAge}s`, 472, 14, C.TEXT, 11, 'right', 'middle', true);

    if (tftState.screen === 0) {
      rRect(8, 32, 228, 74, 6, C.PANEL, C.BORDER);
      txt('NET OIL FLOW RATE (m3/h)', 16, 37, C.MUTED, 10, 'left', 'top', true);
      txt(d.netOilFlow.toFixed(2), 16, 53, C.CYAN, 32, 'left', 'top', true);

      const hiWc = (d.faultMask & 0x02) !== 0;
      const wcCol = hiWc ? C.RED : (d.waterCut > tftState.hiWcPct * 0.8 ? C.AMBER : C.GREEN);
      rRect(244, 32, 228, 74, 6, C.PANEL, hiWc ? C.RED : C.BORDER);
      txt('WATER CUT (%)', 252, 37, C.MUTED, 10, 'left', 'top', true);
      txt(`${d.waterCut.toFixed(1)}%`, 252, 50, wcCol, 30, 'left', 'top', true);
      ctx.fillStyle = C.BAR; ctx.fillRect(252, 93, 212, 7);
      ctx.fillStyle = wcCol; ctx.fillRect(252, 93, Math.round((Math.min(100, d.waterCut) / 100) * 212), 7);
      const tripX = 252 + Math.round((tftState.hiWcPct / 100) * 212);
      ctx.strokeStyle = C.TEXT; ctx.beginPath(); ctx.moveTo(tripX + 0.5, 90); ctx.lineTo(tripX + 0.5, 103); ctx.stroke();

      const cards = [
        ['GROSS CRUDE FLOW', d.grossFlow.toFixed(2), 'm3/h', C.TEXT],
        ['WATER FLOW', d.waterFlow.toFixed(2), 'm3/h', C.BLUE],
        ['MIXTURE DENSITY', d.density.toFixed(1), 'kg/m3', C.AMBER],
        ['TEMPERATURE', d.temp.toFixed(1), 'deg C', C.TEXT]
      ];
      cards.forEach(([t, v, u, col], i) => {
        const x = 8 + i * 118;
        rRect(x, 110, 112, 52, 5, C.PANEL, C.BORDER);
        txt(t, x + 5, 114, C.MUTED, 9, 'left', 'top', true);
        txt(v, x + 5, 127, col, 18, 'left', 'top', true);
        txt(u, x + 5, 149, C.MUTED, 9, 'left', 'top');
      });

      // Separate Dry Oil Density & Water Density cards
      rRect(8, 166, 228, 36, 5, C.PANEL, C.BORDER);
      txt('DRY OIL DENSITY (kg/m3)', 14, 170, C.MUTED, 9, 'left', 'top', true);
      txt(`Ref 15C: ${d.dryOilRef.toFixed(1)} | @T: ${d.compOil.toFixed(1)}`, 14, 184, C.CYAN, 10, 'left', 'top', true);

      rRect(244, 166, 228, 36, 5, C.PANEL, C.BORDER);
      txt('WATER DENSITY (kg/m3)', 250, 170, C.MUTED, 9, 'left', 'top', true);
      txt(`Ref 15C: ${d.waterRef.toFixed(1)} | @T: ${d.compWater.toFixed(1)}`, 250, 184, C.BLUE, 10, 'left', 'top', true);

      rRect(8, 206, 464, 47, 5, C.PANEL, C.BORDER);
      txt(`NET OIL TOT: ${d.totNetOil.toFixed(2)} m3`, 14, 212, C.CYAN, 10, 'left', 'top', true);
      txt(`TOTAL WATER: ${d.totWater.toFixed(2)} m3`, 166, 212, C.BLUE, 10, 'left', 'top', true);
      txt(`GROSS CRUDE TOT: ${d.totGross.toFixed(2)} m3`, 314, 212, C.TEXT, 10, 'left', 'top', true);
      txt(`SHIFT OIL: ${d.shiftOil.toFixed(2)} m3 | MASS: ${Math.round(d.massFlowKgH)} kg/h | PLS: ${d.pulses} | VCF: ${d.vcf.toFixed(4)}`, 14, 232, C.MUTED, 9);

      rRect(8, 257, 464, 26, 4, C.HDR, C.BORDER);
      for (let i = 0; i < 4; i++) txt(`AO${i + 1}:${d.ao[i].toFixed(1)}mA`, 14 + i * 76, 270, C.GREEN, 10, 'left', 'middle', true);
      ['R1', 'R2', 'R3', 'R4'].forEach((r, i) => {
        const rx = 328 + i * 35;
        const on = (d.relayMask & (1 << i)) !== 0;
        rRect(rx, 261, 30, 18, 3, on ? C.AMBER : C.OFF, null);
        txt(r, rx + 15, 270, on ? C.BG : C.MUTED, 10, 'center', 'middle', true);
      });
    } else if (tftState.screen === 1) {
      rRect(8, 34, 230, 248, 6, C.PANEL, C.BORDER);
      txt('4-20 mA OUTPUTS (MCP4725)', 16, 40, C.CYAN, 11, 'left', 'top', true);
      ['Ch1 GROSS CRD', 'Ch2 NET OIL', 'Ch3 WATER CUT', 'Ch4 MIX DENS'].forEach((lbl, i) => {
        const y = 64 + i * 36;
        const cnt = Math.round(((d.ao[i] - 4) / 16) * 4095);
        txt(lbl, 16, y, C.TEXT, 10);
        txt(`${d.ao[i].toFixed(2)} mA (${cnt})`, 228, y, C.GREEN, 10, 'right');
        ctx.fillStyle = C.BAR; ctx.fillRect(16, y + 14, 212, 10);
        ctx.fillStyle = C.BLUE; ctx.fillRect(16, y + 14, Math.round(((d.ao[i] - 4) / 16) * 212), 10);
      });
      txt('RELAY OUTPUTS', 16, 210, C.CYAN, 11, 'left', 'top', true);
      ['R1:FAULT', 'R2:HI-WC', 'R3:PULSE', 'R4:SPARE'].forEach((lbl, i) => {
        const rx = 16 + (i % 2) * 108; const ry = 232 + Math.floor(i / 2) * 22;
        const on = (d.relayMask & (1 << i)) !== 0;
        rRect(rx, ry, 102, 18, 3, on ? C.AMBER : C.OFF, null);
        txt(lbl, rx + 51, ry + 9, on ? C.BG : C.MUTED, 10, 'center', 'middle', true);
      });

      rRect(244, 34, 228, 248, 6, C.PANEL, C.BORDER);
      txt('3-KNOB BENCH SIMULATOR', 252, 40, C.CYAN, 11, 'left', 'top', true);
      [`Flow: ${Math.round(d.massFlowKgH)} kg/h`, `Density: ${d.density.toFixed(1)} kg/m3`, `Temp: ${d.temp.toFixed(1)} C`].forEach((s, i) => {
        const y = 72 + i * 48;
        const sel = tftState.selectedRow === i;
        rRect(252, y, 212, 40, 4, sel ? C.PANEL_HI : C.HDR, sel ? C.CYAN : C.BORDER);
        txt('-', 270, y + 20, C.AMBER, 20, 'center', 'middle', true);
        txt('+', 446, y + 20, C.AMBER, 20, 'center', 'middle', true);
        txt(s, 358, y + 20, C.TEXT, 11, 'center', 'middle', true);
      });
      rRect(252, 224, 102, 46, 5, d.inputMode === 1 ? C.BLUE : C.GREEN, tftState.selectedRow === 3 ? C.TEXT : null);
      txt(d.inputMode === 1 ? 'SRC: SIM' : 'SRC: RS485', 303, 247, C.TEXT, 11, 'center', 'middle', true);
      rRect(362, 224, 102, 46, 5, C.OFF, C.BORDER);
      txt('TOGGLE R4', 413, 247, C.TEXT, 11, 'center', 'middle', true);
    } else if (tftState.screen === 2) {
      if (!tftState.unlocked) {
        rRect(60, 36, 360, 244, 8, C.PANEL, C.BORDER);
        txt('SETTINGS LOCKED - ENTER 4-DIGIT PIN', 240, 54, C.CYAN, 12, 'center', 'middle', true);
        const mask = [0, 1, 2, 3].map((i) => (i < tftState.pinEntry.length ? '*' : '_')).join(' ') + `  [${tftState.pinHover}]`;
        rRect(120, 68, 240, 28, 4, C.BAR, C.CYAN);
        txt(mask, 240, 82, C.TEXT, 13, 'center', 'middle', true);
        const labels = ['1','2','3','DEL','4','5','6','CLR','7','8','9','OK','0','0','OK','OK'];
        for (let r = 0; r < 4; r++) {
          for (let c = 0; c < 4; c++) {
            const x = 120 + c * 60, y = 104 + r * 42;
            const lbl = labels[r * 4 + c];
            const isOk = lbl === 'OK';
            rRect(x, y, 56, 38, 4, isOk ? C.GREEN : C.OFF, C.BORDER);
            txt(lbl, x + 28, y + 19, isOk ? C.BG : C.TEXT, 12, 'center', 'middle', true);
          }
        }
      } else {
        const items = [
          ['Input Mode', demoMode ? 'BENCH SIM' : 'RS485 MODBUS'],
          ['Flowmeter Input Type', 'MASS (kg/h)'],
          ['Dry Oil Density (15C)', `${tftState.oilDensRef.toFixed(1)} kg/m3`],
          ['Water Density (15C)', `${tftState.waterDensRef.toFixed(1)} kg/m3`],
          ['HI-WC Alarm Setpoint', `${tftState.hiWcPct.toFixed(1)} %`],
          ['Gas Detect Margin', `${tftState.gasTol.toFixed(1)} kg/m3`]
        ];
        items.forEach(([lbl, val], row) => {
          const y = 36 + row * 40;
          const sel = row === tftState.selectedRow;
          rRect(8, y, 464, 35, 4, sel ? C.PANEL_HI : C.PANEL, sel ? C.CYAN : C.BORDER);
          txt(lbl, 18, y + 17, sel ? C.CYAN : C.TEXT, 12, 'left', 'middle', true);
          txt(val, 460, y + 17, C.GREEN, 12, 'right', 'middle', true);
        });
      }
    } else {
      rRect(8, 34, 464, 66, 6, C.PANEL, C.BORDER);
      txt('DIAGNOSTICS & SYSTEM STATUS', 16, 40, C.CYAN, 11, 'left', 'top', true);
      txt(`FRAM:${(d.hwHealth & 1) ? 'OK' : 'ERR'} | CfgBkup:${(d.hwHealth & 8) ? 'OK' : 'NONE'} | RTC:${(d.hwHealth & 2) ? 'OK' : 'ERR'} | 4xDAC:${(d.hwHealth & 4) ? 'OK' : 'ERR'}`, 16, 60, C.GREEN, 9);
      txt(`Port1 Master OK:${d.pollOk} Err:${d.pollErr} | Port2 Slave ID:${els.slaveId.value}`, 16, 78, C.MUTED, 10);
      rRect(8, 106, 464, 176, 6, C.PANEL, C.BORDER);
      txt('EVENT & FAULT LOG (NEWEST FIRST)', 16, 112, C.CYAN, 11, 'left', 'top', true);
      const evs = tftState.events.slice(0, 7);
      if (!evs.length) txt('System running nominally.', 16, 140, C.MUTED, 11);
      evs.forEach((line, i) => txt(line, 16, 136 + i * 18, C.TEXT, 10));
    }

    // Nav Bar
    ctx.fillStyle = '#0D1626'; ctx.fillRect(0, 288, 480, 32);
    ctx.strokeStyle = C.BORDER; ctx.beginPath(); ctx.moveTo(0, 288.5); ctx.lineTo(480, 288.5); ctx.stroke();
    ['DASHBOARD', 'I/O & SIM', 'SETTINGS', 'LOGS'].forEach((t, i) => {
      const x = i * 120; const act = tftState.screen === i;
      ctx.fillStyle = act ? C.PANEL_HI : C.HDR; ctx.fillRect(x + 2, 290, 116, 28);
      ctx.strokeStyle = act ? C.CYAN : C.BORDER; ctx.strokeRect(x + 2.5, 290.5, 115, 27);
      txt(t, x + 60, 304, act ? C.CYAN : C.MUTED, 12, 'center', 'middle', true);
    });
  }

  function submitPinChar(ch) {
    if (ch === '<') {
      tftState.pinEntry = tftState.pinEntry.slice(0, -1);
    } else if (ch === 'C') {
      tftState.pinEntry = '';
    } else if (ch === 'K') {
      if (tftState.pinEntry === tftState.configPin) tftState.unlocked = true;
      tftState.pinEntry = '';
    } else if (tftState.pinEntry.length < 4) {
      tftState.pinEntry += ch;
    }
  }

  function handleVirtualKey(key) {
    if (key === 'MENU') {
      tftState.screen = (tftState.screen + 1) % 4;
      tftState.selectedRow = 0;
      if (tftState.screen !== 2) { tftState.unlocked = false; tftState.pinEntry = ''; }
    } else if (tftState.screen === 1) {
      if (key === 'UP') tftState.selectedRow = (tftState.selectedRow + 3) % 4;
      else if (key === 'DOWN') tftState.selectedRow = (tftState.selectedRow + 1) % 4;
      else if ((key === 'LEFT' || key === 'RIGHT') && demoMode) {
        const dir = key === 'RIGHT' ? 1 : -1;
        if (tftState.selectedRow === 0) els.simFlow.value = String(Math.min(120000, Math.max(0, parseFloat(els.simFlow.value) + dir * 2000)));
        if (tftState.selectedRow === 1) els.simDens.value = String(Math.min(1050, Math.max(750, parseFloat(els.simDens.value) + dir * 5)));
        if (tftState.selectedRow === 2) els.simTemp.value = String(Math.min(95, Math.max(5, parseFloat(els.simTemp.value) + dir * 1)));
      } else if (key === 'ENTER' && tftState.selectedRow === 3 && demoMode) {
        tftState.spareRelay = !tftState.spareRelay;
      }
    } else if (tftState.screen === 2) {
      if (!tftState.unlocked) {
        if (key === 'UP' || key === 'RIGHT') tftState.pinHover = (tftState.pinHover + 1) % 10;
        else if (key === 'DOWN' || key === 'LEFT') tftState.pinHover = (tftState.pinHover + 9) % 10;
        else if (key === 'ENTER') {
          tftState.pinEntry += String(tftState.pinHover);
          if (tftState.pinEntry.length === 4) submitPinChar('K');
        }
      } else {
        if (key === 'UP') tftState.selectedRow = (tftState.selectedRow + 5) % 6;
        else if (key === 'DOWN') tftState.selectedRow = (tftState.selectedRow + 1) % 6;
        else if (key === 'LEFT' || key === 'RIGHT') {
          const dir = key === 'RIGHT' ? 1 : -1;
          if (tftState.selectedRow === 2) tftState.oilDensRef = Math.min(980, Math.max(650, tftState.oilDensRef + dir * 2.5));
          if (tftState.selectedRow === 3) tftState.waterDensRef = Math.min(1150, Math.max(950, tftState.waterDensRef + dir * 2.5));
          if (tftState.selectedRow === 4) tftState.hiWcPct = Math.min(95, Math.max(5, tftState.hiWcPct + dir * 1));
          if (tftState.selectedRow === 5) tftState.gasTol = Math.min(80, Math.max(5, tftState.gasTol + dir * 2.5));
        }
      }
    }
    if (demoMode) updateUI(computeDemoTelemetry());
    else if (latestData) drawTftMirror(latestData);
  }

  document.querySelectorAll('.btn-key').forEach((btn) => {
    btn.addEventListener('click', () => handleVirtualKey(btn.dataset.key));
  });

  els.tftCanvas.addEventListener('click', (e) => {
    const rect = els.tftCanvas.getBoundingClientRect();
    const tx = ((e.clientX - rect.left) / rect.width) * 480;
    const ty = ((e.clientY - rect.top) / rect.height) * 320;
    if (ty >= 288) {
      tftState.screen = Math.min(3, Math.floor(tx / 120));
      tftState.selectedRow = 0;
      if (tftState.screen !== 2) { tftState.unlocked = false; tftState.pinEntry = ''; }
      drawTftMirror(latestData);
      return;
    }
    if (tftState.screen === 1 && tx >= 245 && demoMode) {
      if (ty >= 72 && ty < 116) els.simFlow.value = String(Math.min(120000, Math.max(0, parseFloat(els.simFlow.value) + (tx < 358 ? -2000 : 2000))));
      else if (ty >= 120 && ty < 164) els.simDens.value = String(Math.min(1050, Math.max(750, parseFloat(els.simDens.value) + (tx < 358 ? -5 : 5))));
      else if (ty >= 168 && ty < 212) els.simTemp.value = String(Math.min(95, Math.max(5, parseFloat(els.simTemp.value) + (tx < 358 ? -1 : 1))));
      else if (ty >= 224 && ty < 270 && tx >= 362) tftState.spareRelay = !tftState.spareRelay;
      updateUI(computeDemoTelemetry());
    } else if (tftState.screen === 2 && !tftState.unlocked && tx >= 120 && tx <= 360 && ty >= 104 && ty <= 272) {
      const col = Math.floor((tx - 120) / 60);
      const row = Math.floor((ty - 104) / 42);
      const map = ['1','2','3','<','4','5','6','C','7','8','9','K','0','0','K','K'];
      submitPinChar(map[row * 4 + col]);
      drawTftMirror(latestData);
    }
  });

  function updateUI(d) {
    latestData = d;
    document.getElementById('valNetOil').textContent = d.netOilFlow.toFixed(2);
    document.getElementById('valWaterCut').textContent = `${d.waterCut.toFixed(1)}%`;
    document.getElementById('valGrossFlow').textContent = d.grossFlow.toFixed(2);
    document.getElementById('valWaterFlow').textContent = d.waterFlow.toFixed(2);
    document.getElementById('valDensity').textContent = d.density.toFixed(1);
    document.getElementById('valTemp').textContent = d.temp.toFixed(1);
    document.getElementById('valVcf').textContent = d.vcf.toFixed(4);
    document.getElementById('valMassFlow').textContent = Math.round(d.massFlowKgH).toLocaleString();
    document.getElementById('valDryOilRef').textContent = d.dryOilRef.toFixed(1);
    document.getElementById('valWaterRef').textContent = d.waterRef.toFixed(1);
    document.getElementById('valCompOil').textContent = d.compOil.toFixed(1);
    document.getElementById('valCompWater').textContent = d.compWater.toFixed(1);
    document.getElementById('lblHiWc').textContent = `${tftState.hiWcPct.toFixed(1)}%`;
    document.getElementById('valMeterLink').textContent = d.meterOnline ? 'ONLINE' : 'COMM LOSS';
    document.getElementById('valInputMode').textContent = d.inputMode === 1 ? 'SIMULATOR' : 'CORIOLIS';
    document.getElementById('valFlowType').textContent = d.flowInputType === 1 ? 'MASS kg/h' : (d.flowInputType === 2 ? 'MASS t/h' : 'VOL m³/h');
    document.getElementById('valPollStats').textContent = `${d.pollOk}/${d.pollErr}`;
    document.getElementById('valPulses').textContent = String(d.pulses);

    const wcEl = document.getElementById('valWaterCut');
    const wcBar = document.getElementById('wcBar');
    const hiWc = (d.faultMask & 0x02) !== 0;
    const gasFault = (d.faultMask & 0x100) !== 0;
    wcEl.className = `kpi-value ${hiWc ? 'accent-red' : 'accent-green'}`;
    wcBar.style.inlineSize = `${Math.min(100, Math.max(0, d.waterCut))}%`;
    wcBar.style.background = hiWc ? 'var(--red)' : 'var(--green)';

    document.getElementById('totNetOil').textContent = `${d.totNetOil.toFixed(2)} m³`;
    document.getElementById('totWater').textContent = `${d.totWater.toFixed(2)} m³`;
    document.getElementById('totGross').textContent = `${d.totGross.toFixed(2)} m³`;
    document.getElementById('totShiftOil').textContent = `${d.shiftOil.toFixed(2)} m³`;
    document.getElementById('totShiftWater').textContent = `${d.shiftWater.toFixed(2)} m³`;

    for (let i = 0; i < 4; i++) {
      const mA = d.ao[i];
      document.getElementById(`aoVal${i}`).textContent = `${mA.toFixed(2)} mA`;
      document.getElementById(`aoBar${i}`).style.inlineSize = `${Math.min(100, Math.max(0, ((mA - 4) / 16) * 100))}%`;
      const rel = document.getElementById(`rel${i}`);
      rel.className = `hw-badge ${(d.relayMask & (1 << i)) !== 0 ? 'hw-trip' : ''}`;
    }

    const setHw = (id, ok, okTxt, errTxt) => {
      const el = document.getElementById(id);
      el.textContent = ok ? okTxt : errTxt;
      el.className = `hw-badge ${ok ? 'hw-ok' : 'hw-err'}`;
    };
    setHw('hwFram', (d.hwHealth & 0x01) !== 0, 'FRAM: OK', 'FRAM: ERR');
    setHw('hwRtc', (d.hwHealth & 0x02) !== 0, 'RTC (DS3231): OK', 'RTC: ERR');
    setHw('hwCfgBkup', (d.hwHealth & 0x08) !== 0, 'CFG BACKUP: OK', 'CFG BACKUP: NONE');
    setHw('hwPort1', d.meterOnline === 1, 'PORT 1: ONLINE', 'PORT 1: COMM LOSS');

    const banner = document.getElementById('faultBanner');
    const activeFaults = d.faultMask & ~0x80;
    banner.className = `banner ${activeFaults === 0 ? 'banner-ok' : 'banner-fault'}`;
    document.getElementById('faultTitle').textContent = activeFaults === 0 ? 'SYSTEM NORMAL' : `ALARM / FAULT (0x${activeFaults.toString(16).toUpperCase()})`;
    document.getElementById('faultDetail').textContent = activeFaults === 0
      ? 'All process, FRAM, RTC, and DAC checks nominal.'
      : [
          (activeFaults & 0x01) ? 'Flowmeter Comm-Loss' : '',
          (activeFaults & 0x100) ? 'Entrained / Free Gas Detected' : '',
          (activeFaults & 0x200) ? 'Unreliable Computation' : '',
          (activeFaults & 0x02) ? 'High Water Cut (HI-WC)' : '',
          (activeFaults & 0x10) ? 'FRAM Error' : '',
          (activeFaults & 0x20) ? 'RTC Error' : '',
          (activeFaults & 0x40) ? 'DAC Error' : ''
        ].filter(Boolean).join(' • ');

    const dt = new Date(d.unixTime * 1000);
    const stamp = dt.toISOString().replace('T', ' ').slice(0, 19);
    document.getElementById('rtcTime').textContent = stamp;
    document.getElementById('dataAge').textContent = String(d.dataAge);

    if (tftState.events.length === 0) {
      tftState.events.unshift(`${stamp} | BOOT       | WC:${d.waterCut.toFixed(1)}%`);
    } else if (gasFault && !tftState.events[0].includes('GAS/UNREL')) {
      tftState.events.unshift(`${stamp} | GAS/UNREL  | D:${d.density.toFixed(1)}`);
    } else if (hiWc && !tftState.events[0].includes('HI-WC')) {
      tftState.events.unshift(`${stamp} | HI-WC TRIP | WC:${d.waterCut.toFixed(1)}%`);
    }

    drawTftMirror(d);

    trendHistory.push({ netOil: d.netOilFlow, wc: d.waterCut, gross: d.grossFlow });
    if (trendHistory.length > 60) trendHistory.shift();
    drawTrendChart();

    csvLog.push([
      new Date().toISOString(),
      d.massFlowKgH.toFixed(1), d.grossFlow.toFixed(3), d.netOilFlow.toFixed(3), d.waterFlow.toFixed(3),
      d.waterCut.toFixed(2), d.density.toFixed(2), d.dryOilRef.toFixed(1), d.waterRef.toFixed(1), d.temp.toFixed(2),
      d.totNetOil.toFixed(3), d.totWater.toFixed(3), d.totGross.toFixed(3),
      `0x${d.faultMask.toString(16)}`
    ]);
    els.csvBtn.textContent = `Export CSV (${csvLog.length})`;

    renderRegisterTable(d);
  }

  function renderRegisterTable(d) {
    const rows = [
      ['0..1', 'Gross Crude Flow Rate', 'float32', d.grossFlow.toFixed(3), 'm³/h'],
      ['2..3', 'Net Oil Flow Rate', 'float32', d.netOilFlow.toFixed(3), 'm³/h'],
      ['4..5', 'Water Flow Rate', 'float32', d.waterFlow.toFixed(3), 'm³/h'],
      ['6..7', 'Water Cut', 'float32', d.waterCut.toFixed(2), '%'],
      ['8..9', 'Mixture Density (Measured)', 'float32', d.density.toFixed(2), 'kg/m³'],
      ['10..11', 'Fluid Temperature', 'float32', d.temp.toFixed(2), '°C'],
      ['12..13', 'Dry Oil Density (@T)', 'float32', d.compOil.toFixed(2), 'kg/m³'],
      ['14..15', 'Water Density (@T)', 'float32', d.compWater.toFixed(2), 'kg/m³'],
      ['16..17', 'Volume Correction Factor', 'float32', d.vcf.toFixed(4), 'API VCF'],
      ['18..19', 'Gross Crude Total', 'float32', d.totGross.toFixed(3), 'm³'],
      ['20..21', 'Net Oil Total', 'float32', d.totNetOil.toFixed(3), 'm³'],
      ['22..23', 'Total Water', 'float32', d.totWater.toFixed(3), 'm³'],
      ['28..35', '4-20 mA [Gross,Oil,WC,Dens]', 'float32×4', d.ao.map((v) => v.toFixed(2)).join(', '), 'mA'],
      ['36', 'Fault Bitmask', 'uint16', `0x${d.faultMask.toString(16).padStart(4, '0')}`, 'Bit8=Gas, Bit9=Unrel'],
      ['50..51', 'Dry Oil Density (Ref 15C)', 'float32', d.dryOilRef.toFixed(1), 'kg/m³'],
      ['52..53', 'Water Density (Ref 15C)', 'float32', d.waterRef.toFixed(1), 'kg/m³'],
      ['54..55', 'Mixture Mass Flow Rate', 'float32', d.massFlowKgH.toFixed(1), 'kg/h']
    ];
    els.regTableBody.innerHTML = rows.map(([reg, name, type, val, unit]) =>
      `<tr><th>${reg}</th><td>${name}</td><td>${type}</td><td><strong>${val}</strong></td><td>${unit}</td></tr>`
    ).join('');
  }

  function drawTrendChart() {
    const c = els.trendCanvas;
    const ctx = c.getContext('2d');
    const style = getComputedStyle(document.documentElement);
    const borderCol = style.getPropertyValue('--border').trim() || '#2b4366';
    const mutedCol = style.getPropertyValue('--muted').trim() || '#8ba3c7';
    const cyanCol = style.getPropertyValue('--cyan').trim() || '#22d3ee';
    const greenCol = style.getPropertyValue('--green').trim() || '#22c55e';
    const blueCol = style.getPropertyValue('--blue').trim() || '#3b82f6';

    ctx.clearRect(0, 0, c.width, c.height);
    const padL = 42, padR = 12, padT = 12, padB = 22;
    const w = c.width - padL - padR;
    const h = c.height - padT - padB;

    ctx.strokeStyle = borderCol;
    ctx.lineWidth = 1;
    ctx.font = '11px ui-monospace, monospace';
    ctx.fillStyle = mutedCol;
    for (let g = 0; g <= 4; g++) {
      const y = padT + (h * g) / 4;
      ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(padL + w, y); ctx.stroke();
      ctx.fillText(String(120 - g * 30), 6, y + 4);
    }

    const plotSeries = (key, maxVal, color) => {
      if (trendHistory.length < 2) return;
      ctx.strokeStyle = color;
      ctx.lineWidth = 2;
      ctx.beginPath();
      trendHistory.forEach((pt, idx) => {
        const x = padL + (idx / 59) * w;
        const norm = Math.min(1, Math.max(0, pt[key] / maxVal));
        const y = padT + h - norm * h;
        if (idx === 0) ctx.moveTo(x, y);
        else ctx.lineTo(x, y);
      });
      ctx.stroke();
    };

    plotSeries('gross', 120, blueCol);
    plotSeries('netOil', 120, cyanCol);
    plotSeries('wc', 100, greenCol);
  }

  async function tick() {
    if (demoMode) {
      updateUI(computeDemoTelemetry());
      return;
    }
    try {
      const slaveId = parseInt(els.slaveId.value, 10) || 10;
      const regs = await modbus.readInputRegisters(slaveId, 0, 58, 900);
      updateUI(decodeModbusRegs(regs));
      els.connStatus.textContent = 'USB-RS485 LIVE';
      els.connStatus.className = 'status-pill status-live';
    } catch (err) {
      els.connStatus.textContent = `POLL ERR: ${err.message}`;
      els.connStatus.className = 'status-pill status-err';
    }
  }

  els.connectBtn.addEventListener('click', async () => {
    if (modbus.port) {
      await modbus.disconnect();
      demoMode = true;
      els.demoPanel.hidden = false;
      els.connectBtn.textContent = 'Connect USB-RS485';
      els.demoBtn.setAttribute('aria-pressed', 'true');
      els.demoBtn.textContent = 'Demo Mode: ON';
      els.connStatus.textContent = 'DEMO ACTIVE';
      els.connStatus.className = 'status-pill status-demo';
      return;
    }
    try {
      const baud = parseInt(els.baudSelect.value, 10) || 19200;
      await modbus.connect(baud);
      demoMode = false;
      els.demoPanel.hidden = true;
      els.connectBtn.textContent = 'Disconnect USB-RS485';
      els.demoBtn.setAttribute('aria-pressed', 'false');
      els.demoBtn.textContent = 'Demo Mode: OFF';
      els.connStatus.textContent = 'CONNECTED';
      els.connStatus.className = 'status-pill status-live';
    } catch (err) {
      alert(`Serial connection failed: ${err.message}`);
    }
  });

  els.demoBtn.addEventListener('click', () => {
    if (modbus.port) return;
    demoMode = !demoMode;
    els.demoPanel.hidden = !demoMode;
    els.demoBtn.setAttribute('aria-pressed', String(demoMode));
    els.demoBtn.textContent = demoMode ? 'Demo Mode: ON' : 'Demo Mode: OFF';
    els.connStatus.textContent = demoMode ? 'DEMO ACTIVE' : 'PAUSED';
    els.connStatus.className = `status-pill ${demoMode ? 'status-demo' : 'status-err'}`;
  });

  [els.simFlow, els.simDens, els.simTemp].forEach((s) => {
    s.addEventListener('input', () => { if (demoMode) updateUI(computeDemoTelemetry()); });
  });

  els.csvBtn.addEventListener('click', () => {
    const header = 'timestamp,mass_kgh,gross_crude_m3h,net_oil_m3h,water_m3h,water_cut_pct,mix_density_kgm3,dry_oil_ref,water_ref,temp_c,net_oil_tot_m3,total_water_m3,gross_crude_tot_m3,fault_mask\n';
    const body = csvLog.map((r) => r.join(',')).join('\n');
    const blob = new Blob([header + body], { type: 'text/csv' });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = `noc_telemetry_${new Date().toISOString().slice(0, 19).replace(/[:T]/g, '-')}.csv`;
    a.click();
  });

  window.matchMedia('(prefers-color-scheme: dark)').addEventListener('change', drawTrendChart);

  tick();
  setInterval(tick, 1000);
})();
