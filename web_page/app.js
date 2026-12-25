// Net Oil Computer (NOC) SCADA Dashboard Controller
(() => {
  const modbus = new ModbusRtuSerial();
  let demoMode = true;
  let pollTimer = null;
  const trendHistory = [];
  const csvLog = [];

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
    regTableBody: document.getElementById('regTableBody')
  };

  function computeDemoTelemetry() {
    const grossFlow = parseFloat(els.simFlow.value);
    const density = parseFloat(els.simDens.value);
    const temp = parseFloat(els.simTemp.value);

    els.lblDemoFlow.textContent = `${grossFlow.toFixed(1)} m³/h`;
    els.lblDemoDens.textContent = `${density.toFixed(1)} kg/m³`;
    els.lblDemoTemp.textContent = `${temp.toFixed(1)} °C`;

    const dT = temp - 15.0;
    const compOil = 850.0 * (1 - 0.00080 * dT);
    const compWater = 1000.0 * (1 - 0.00021 * dT);
    const vcf = Math.exp(-0.00080 * dT * (1 + 0.8 * 0.00080 * dT));
    const wcFrac = Math.min(1, Math.max(0, (density - compOil) / (compWater - compOil)));
    const waterCut = wcFrac * 100;
    const netOilFlow = grossFlow * (1 - wcFrac) * vcf;
    const waterFlow = grossFlow * wcFrac;

    // Integrate 1-second slice into demo totalizers
    const dtHours = 1 / 3600;
    demoTotals.gross += grossFlow * dtHours;
    demoTotals.netOil += netOilFlow * dtHours;
    demoTotals.water += waterFlow * dtHours;
    demoTotals.shiftOil += netOilFlow * dtHours;
    demoTotals.shiftWater += waterFlow * dtHours;
    demoTotals.pollOk++;

    const ao = [
      4 + Math.min(1, Math.max(0, netOilFlow / 100)) * 16,
      4 + Math.min(1, Math.max(0, waterCut / 100)) * 16,
      4 + Math.min(1, Math.max(0, grossFlow / 100)) * 16,
      4 + Math.min(1, Math.max(0, (density - 750) / 300)) * 16
    ];

    const hiWc = waterCut >= 50.0;
    const faultMask = (hiWc ? 0x02 : 0) | 0x80;
    const relayMask = hiWc ? 0x02 : 0x00;

    return {
      grossFlow, netOilFlow, waterFlow, waterCut, density, temp,
      compOil, compWater, vcf,
      totGross: demoTotals.gross,
      totNetOil: demoTotals.netOil,
      totWater: demoTotals.water,
      shiftOil: demoTotals.shiftOil,
      shiftWater: demoTotals.shiftWater,
      ao,
      faultMask,
      relayMask,
      inputMode: 1,
      meterOnline: 1,
      dataAge: 0,
      hwHealth: 0x07,
      unixTime: Math.floor(Date.now() / 1000),
      pulses: demoTotals.pulses,
      pollOk: demoTotals.pollOk,
      pollErr: demoTotals.pollErr
    };
  }

  function decodeModbusRegs(regs) {
    const f = (r) => ModbusRtuSerial.decodeFloat32ABCD(regs, r);
    const u32 = (r) => ModbusRtuSerial.decodeUint32(regs, r);
    return {
      grossFlow: f(0),
      netOilFlow: f(2),
      waterFlow: f(4),
      waterCut: f(6),
      density: f(8),
      temp: f(10),
      compOil: f(12),
      compWater: f(14),
      vcf: f(16),
      totGross: f(18),
      totNetOil: f(20),
      totWater: f(22),
      shiftOil: f(24),
      shiftWater: f(26),
      ao: [f(28), f(30), f(32), f(34)],
      faultMask: regs[36],
      relayMask: regs[37],
      inputMode: regs[38],
      meterOnline: regs[39],
      dataAge: regs[40],
      hwHealth: regs[41],
      unixTime: u32(42),
      pulses: u32(44),
      pollOk: u32(46),
      pollErr: u32(48)
    };
  }

  function updateUI(d) {
    document.getElementById('valNetOil').textContent = d.netOilFlow.toFixed(2);
    document.getElementById('valWaterCut').textContent = `${d.waterCut.toFixed(1)}%`;
    document.getElementById('valGrossFlow').textContent = d.grossFlow.toFixed(2);
    document.getElementById('valWaterFlow').textContent = d.waterFlow.toFixed(2);
    document.getElementById('valDensity').textContent = d.density.toFixed(1);
    document.getElementById('valTemp').textContent = d.temp.toFixed(1);
    document.getElementById('valVcf').textContent = d.vcf.toFixed(4);
    document.getElementById('valCompOil').textContent = d.compOil.toFixed(1);
    document.getElementById('valCompWater').textContent = d.compWater.toFixed(1);
    document.getElementById('valMeterLink').textContent = d.meterOnline ? 'ONLINE' : 'COMM LOSS';
    document.getElementById('valInputMode').textContent = d.inputMode === 1 ? 'SIMULATOR' : 'CORIOLIS';
    document.getElementById('valPollStats').textContent = `${d.pollOk} / ${d.pollErr}`;
    document.getElementById('valPulses').textContent = String(d.pulses);

    const wcEl = document.getElementById('valWaterCut');
    const wcBar = document.getElementById('wcBar');
    const hiWc = (d.faultMask & 0x02) !== 0;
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
      const active = (d.relayMask & (1 << i)) !== 0;
      rel.className = `hw-badge ${active ? 'hw-trip' : ''}`;
    }

    const setHw = (id, ok, okTxt, errTxt) => {
      const el = document.getElementById(id);
      el.textContent = ok ? okTxt : errTxt;
      el.className = `hw-badge ${ok ? 'hw-ok' : 'hw-err'}`;
    };
    setHw('hwFram', (d.hwHealth & 0x01) !== 0, 'FRAM: OK', 'FRAM: ERR');
    setHw('hwRtc', (d.hwHealth & 0x02) !== 0, 'RTC (DS3231): OK', 'RTC: ERR');
    setHw('hwDac', (d.hwHealth & 0x04) !== 0, '4×DAC (TCA9548A): OK', 'DAC: ERR');
    setHw('hwPort1', d.meterOnline === 1, 'PORT 1: ONLINE', 'PORT 1: COMM LOSS');

    const banner = document.getElementById('faultBanner');
    const activeFaults = d.faultMask & ~0x80;
    banner.className = `banner ${activeFaults === 0 ? 'banner-ok' : 'banner-fault'}`;
    document.getElementById('faultTitle').textContent = activeFaults === 0 ? 'SYSTEM NORMAL' : `FAULT / ALARM (0x${activeFaults.toString(16).toUpperCase()})`;
    document.getElementById('faultDetail').textContent = activeFaults === 0
      ? 'All process, FRAM, RTC, and DAC checks nominal.'
      : [
          (activeFaults & 0x01) ? 'Flowmeter Comm-Loss' : '',
          (activeFaults & 0x02) ? 'High Water Cut (HI-WC)' : '',
          (activeFaults & 0x10) ? 'FRAM Error' : '',
          (activeFaults & 0x20) ? 'RTC Error' : '',
          (activeFaults & 0x40) ? 'DAC Error' : ''
        ].filter(Boolean).join(' • ');

    const dt = new Date(d.unixTime * 1000);
    document.getElementById('rtcTime').textContent = dt.toISOString().replace('T', ' ').slice(0, 19);
    document.getElementById('dataAge').textContent = String(d.dataAge);

    trendHistory.push({ netOil: d.netOilFlow, wc: d.waterCut, gross: d.grossFlow });
    if (trendHistory.length > 60) trendHistory.shift();
    drawTrendChart();

    csvLog.push([
      new Date().toISOString(),
      d.grossFlow.toFixed(3), d.netOilFlow.toFixed(3), d.waterFlow.toFixed(3),
      d.waterCut.toFixed(2), d.density.toFixed(2), d.temp.toFixed(2),
      d.totNetOil.toFixed(3), d.totWater.toFixed(3),
      `0x${d.faultMask.toString(16)}`
    ]);
    els.csvBtn.textContent = `Export CSV (${csvLog.length})`;

    renderRegisterTable(d);
  }

  function renderRegisterTable(d) {
    const rows = [
      ['0..1', 'Gross Flow', 'float32', d.grossFlow.toFixed(3), 'm³/h'],
      ['2..3', 'Net Oil Flow', 'float32', d.netOilFlow.toFixed(3), 'm³/h'],
      ['4..5', 'Water Flow', 'float32', d.waterFlow.toFixed(3), 'm³/h'],
      ['6..7', 'Water Cut', 'float32', d.waterCut.toFixed(2), '%'],
      ['8..9', 'Mixture Density', 'float32', d.density.toFixed(2), 'kg/m³'],
      ['10..11', 'Fluid Temperature', 'float32', d.temp.toFixed(2), '°C'],
      ['16..17', 'Volume Correction Factor', 'float32', d.vcf.toFixed(4), 'API VCF'],
      ['18..19', 'Cumulative Gross', 'float32', d.totGross.toFixed(3), 'm³'],
      ['20..21', 'Cumulative Net Oil', 'float32', d.totNetOil.toFixed(3), 'm³'],
      ['22..23', 'Cumulative Water', 'float32', d.totWater.toFixed(3), 'm³'],
      ['28..35', 'Analog Outputs AO1..AO4', 'float32×4', d.ao.map((v) => v.toFixed(2)).join(', '), 'mA'],
      ['36', 'Fault Bitmask', 'uint16', `0x${d.faultMask.toString(16).padStart(4, '0')}`, 'Bitmask'],
      ['37', 'Relay Bitmask', 'uint16', `0b${d.relayMask.toString(2).padStart(4, '0')}`, 'R4..R1'],
      ['44..45', 'Volumetric Oil Pulses', 'uint32', String(d.pulses), 'Pulses']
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
      const regs = await modbus.readInputRegisters(slaveId, 0, 50, 900);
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

  els.csvBtn.addEventListener('click', () => {
    const header = 'timestamp,gross_m3h,net_oil_m3h,water_m3h,water_cut_pct,density_kgm3,temp_c,tot_oil_m3,tot_water_m3,fault_mask\n';
    const body = csvLog.map((r) => r.join(',')).join('\n');
    const blob = new Blob([header + body], { type: 'text/csv' });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = `noc_telemetry_${new Date().toISOString().slice(0, 19).replace(/[:T]/g, '-')}.csv`;
    a.click();
  });

  window.matchMedia('(prefers-color-scheme: dark)').addEventListener('change', drawTrendChart);

  tick();
  pollTimer = setInterval(tick, 1000);
})();
