"""Check a Vivado hardware export (.xsa) against the firmware's DMA packet contract.

    python3 tools/xsa_contract.py path/to/export.xsa [more.xsa ...]

Reads the block-design .hwh inside each XSA (stdlib only) and compares:
  packetizer PACKET_LEN x stream beat bytes  ==  RX_LENGTH       (one TLAST per DMA buffer)
  stream beat bytes                          ==  RECORD_BYTES
  RX_LENGTH fits the DMA length register     (c_sg_length_width bits)
  s2mm_introut reaches IRQ_F2P               (the ring is interrupt driven)
RX_LENGTH and RECORD_BYTES come from firmware/src/app_config.h.
"""
import re
import sys
import zipfile
import xml.etree.ElementTree as ET
from pathlib import Path

APP_CONFIG = Path(__file__).resolve().parents[1] / 'firmware' / 'src' / 'app_config.h'


def firmware_contract(path=APP_CONFIG):
    text = Path(path).read_text()

    def value(name):
        match = re.search(rf'#define\s+{name}\s+(\d+)U?', text)
        if not match:
            raise ValueError(f'{name} not found in {path}')
        return int(match.group(1))

    return dict(rx_length=value('RX_LENGTH'), record_bytes=value('RECORD_BYTES'))


def read_hwh(xsa_path):
    with zipfile.ZipFile(xsa_path) as z:
        names = [n for n in z.namelist() if n.endswith('.hwh') and 'smartconnect' not in n]
        if len(names) != 1:
            raise ValueError(f'expected one block-design .hwh in {xsa_path}, found {names}')
        return z.read(names[0])


def hardware_facts(hwh_bytes):
    root = ET.fromstring(hwh_bytes)
    modules = {m.get('INSTANCE'): m for m in root.iter('MODULE')}

    def params(instance):
        module = modules.get(instance)
        if module is None:
            raise ValueError(f'{instance} not in block design')
        return {p.get('NAME'): p.get('VALUE') for p in module.iter('PARAMETER')}

    def peers(instance, port):
        for p in modules[instance].iter('PORT'):
            if p.get('NAME') == port:
                return {(c.get('INSTANCE'), c.get('PORT')) for c in p.iter('CONNECTION')}
        return set()

    packetizer = params('axis_packetizer_0')
    fifo = params('axis_data_fifo_0')
    dma = params('axi_dma_0')
    irq_path = peers('axi_dma_0', 's2mm_introut')
    irq_wired = any(inst == 'processing_system7_0' and port == 'IRQ_F2P' for inst, port in irq_path)
    for inst, _ in irq_path:
        if inst in modules and inst != 'processing_system7_0':
            irq_wired |= ('processing_system7_0', 'IRQ_F2P') in peers(inst, 'dout')
    gate = peers('axis_gate_0', 'stream_enable') if 'axis_gate_0' in modules else set()
    return dict(
        packet_beats=int(packetizer['PACKET_LEN']),
        beat_bytes=int(fifo['TDATA_NUM_BYTES']),
        length_width=int(dma['c_sg_length_width']),
        s2mm_bytes=int(dma['c_s_axis_s2mm_tdata_width']) // 8,
        irq_wired=irq_wired,
        gate_source=sorted(f'{i}.{p}' for i, p in gate),
    )


def check(facts, contract):
    """Return a list of contract violations (empty means the export matches)."""
    problems = []
    packet = facts['packet_beats'] * facts['beat_bytes']
    if packet != contract['rx_length']:
        problems.append(f"packet {facts['packet_beats']} x {facts['beat_bytes']} B = {packet} B "
                        f"!= RX_LENGTH {contract['rx_length']} B")
    if facts['beat_bytes'] != contract['record_bytes']:
        problems.append(f"stream beat {facts['beat_bytes']} B != RECORD_BYTES {contract['record_bytes']} B")
    if contract['rx_length'] >= 1 << facts['length_width']:
        problems.append(f"RX_LENGTH {contract['rx_length']} does not fit a "
                        f"{facts['length_width']}-bit DMA length register")
    if not facts['irq_wired']:
        problems.append('axi_dma_0/s2mm_introut does not reach IRQ_F2P (ring needs the interrupt)')
    return problems


def main(paths):
    contract = firmware_contract()
    print(f"firmware: RX_LENGTH={contract['rx_length']} RECORD_BYTES={contract['record_bytes']}")
    failed = 0
    for path in paths:
        facts = hardware_facts(read_hwh(path))
        problems = check(facts, contract)
        failed += bool(problems)
        print(f"{path}: packet={facts['packet_beats']}x{facts['beat_bytes']}B="
              f"{facts['packet_beats'] * facts['beat_bytes']}B len_width={facts['length_width']} "
              f"irq={'yes' if facts['irq_wired'] else 'NO'} gate<-{','.join(facts['gate_source']) or '-'}")
        for problem in problems:
            print(f'  MISMATCH: {problem}')
        if not problems:
            print('  OK')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
