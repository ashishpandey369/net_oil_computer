// Web Serial Modbus RTU Master for NOC Port 2 Slave Shadow Registers (FC04 / FC03)
// Connects directly in Chrome/Edge to the Waveshare Industrial USB-to-RS485 adapter.

class ModbusRtuSerial {
  constructor() {
    this.port = null;
    this.reader = null;
    this.writer = null;
    this.rxBuffer = [];
  }

  static isSupported() {
    return typeof navigator !== 'undefined' && 'serial' in navigator;
  }

  static crc16(bytes) {
    let crc = 0xFFFF;
    for (let i = 0; i < bytes.length; i++) {
      crc ^= bytes[i];
      for (let b = 0; b < 8; b++) {
        crc = (crc & 1) ? ((crc >>> 1) ^ 0xA001) : (crc >>> 1);
      }
    }
    return crc;
  }

  async connect(baudRate = 19200) {
    if (!ModbusRtuSerial.isSupported()) {
      throw new Error('Web Serial API requires Chrome or Edge over HTTPS or localhost.');
    }
    this.port = await navigator.serial.requestPort();
    await this.port.open({ baudRate, dataBits: 8, stopBits: 1, parity: 'none' });
    this.writer = this.port.writable.getWriter();
    this.reader = this.port.readable.getReader();
  }

  async disconnect() {
    try { if (this.reader) { await this.reader.cancel(); this.reader.releaseLock(); } } catch {}
    try { if (this.writer) { this.writer.releaseLock(); } } catch {}
    try { if (this.port) { await this.port.close(); } } catch {}
    this.reader = null;
    this.writer = null;
    this.port = null;
  }

  async readInputRegisters(slaveId, startReg, count, timeoutMs = 800) {
    if (!this.writer || !this.reader) throw new Error('Serial port not open');

    const frame = [
      slaveId & 0xFF,
      0x04,
      (startReg >> 8) & 0xFF,
      startReg & 0xFF,
      (count >> 8) & 0xFF,
      count & 0xFF
    ];
    const crc = ModbusRtuSerial.crc16(frame);
    frame.push(crc & 0xFF, (crc >> 8) & 0xFF);

    this.rxBuffer = [];
    await this.writer.write(new Uint8Array(frame));

    const expectedBytes = 5 + count * 2;
    const deadline = performance.now() + timeoutMs;

    while (this.rxBuffer.length < expectedBytes) {
      const remaining = deadline - performance.now();
      if (remaining <= 0) throw new Error('Modbus RTU timeout');

      const readPromise = this.reader.read();
      const timeoutPromise = new Promise((_, rej) => setTimeout(() => rej(new Error('Read timeout')), remaining));
      const { value, done } = await Promise.race([readPromise, timeoutPromise]);
      if (done) break;
      if (value) {
        for (const byte of value) this.rxBuffer.push(byte);
      }
    }

    if (this.rxBuffer.length < expectedBytes) {
      throw new Error(`Short frame (${this.rxBuffer.length}/${expectedBytes} bytes)`);
    }

    const payload = this.rxBuffer.slice(0, expectedBytes - 2);
    const rxCrc = this.rxBuffer[expectedBytes - 2] | (this.rxBuffer[expectedBytes - 1] << 8);
    if (ModbusRtuSerial.crc16(payload) !== rxCrc) {
      throw new Error('CRC mismatch');
    }
    if (payload[0] !== (slaveId & 0xFF) || payload[1] !== 0x04) {
      throw new Error('Unexpected Modbus header/exception');
    }

    const regs = new Uint16Array(count);
    for (let i = 0; i < count; i++) {
      regs[i] = (payload[3 + i * 2] << 8) | payload[4 + i * 2];
    }
    return regs;
  }

  static decodeFloat32ABCD(regs, offset) {
    const buf = new ArrayBuffer(4);
    const view = new DataView(buf);
    view.setUint16(0, regs[offset], false);
    view.setUint16(2, regs[offset + 1], false);
    return view.getFloat32(0, false);
  }

  static decodeUint32(regs, offset) {
    return ((regs[offset] << 16) >>> 0) + regs[offset + 1];
  }
}

window.ModbusRtuSerial = ModbusRtuSerial;
