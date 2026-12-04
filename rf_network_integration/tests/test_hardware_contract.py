"""DMA packet contract between a hardware export and firmware/src/app_config.h."""
import io
import os
import sys
import unittest
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from xsa_contract import check, firmware_contract, hardware_facts, read_hwh  # noqa: E402

ACTIVE_XSA = Path(os.environ.get(
    'RF_XSA',
    Path(__file__).resolve().parents[3] / 'vitis_rf_probe' / 'rf_probe_platform' / 'hw' /
    'eclypse_test_wrapper.xsa'))


def synthetic_hwh(packet_len, beat_bytes, irq=True):
    irq_port = ('<PORT NAME="s2mm_introut"><CONNECTIONS>'
                '<CONNECTION INSTANCE="xlconcat_0" PORT="In0"/></CONNECTIONS></PORT>'
                if irq else '<PORT NAME="s2mm_introut"/>')
    return f'''<EDKSYSTEM><MODULES>
  <MODULE INSTANCE="axis_packetizer_0"><PARAMETERS>
    <PARAMETER NAME="PACKET_LEN" VALUE="{packet_len}"/></PARAMETERS></MODULE>
  <MODULE INSTANCE="axis_data_fifo_0"><PARAMETERS>
    <PARAMETER NAME="TDATA_NUM_BYTES" VALUE="{beat_bytes}"/></PARAMETERS></MODULE>
  <MODULE INSTANCE="axi_dma_0"><PARAMETERS>
    <PARAMETER NAME="c_sg_length_width" VALUE="17"/>
    <PARAMETER NAME="c_s_axis_s2mm_tdata_width" VALUE="128"/></PARAMETERS>
    <PORTS>{irq_port}</PORTS></MODULE>
  <MODULE INSTANCE="xlconcat_0"><PORTS><PORT NAME="dout"><CONNECTIONS>
    <CONNECTION INSTANCE="processing_system7_0" PORT="IRQ_F2P"/></CONNECTIONS></PORT></PORTS></MODULE>
  <MODULE INSTANCE="processing_system7_0"/>
</MODULES></EDKSYSTEM>'''.encode()


class ContractCheckerTests(unittest.TestCase):
    contract = dict(rx_length=98304, record_bytes=24)

    def test_firmware_constants(self):
        self.assertEqual(firmware_contract(), self.contract)

    def test_dual_channel_export_matches(self):
        # Oct 19 (66c06c) and Oct 21 (9324c3, active): 4096 x 24 B packets.
        self.assertEqual(check(hardware_facts(synthetic_hwh(4096, 24)), self.contract), [])

    def test_single_channel_export_is_half_size(self):
        # Sep 29 (5a40eb, still tracked under software/): 4096 x 12 B packets.
        problems = check(hardware_facts(synthetic_hwh(4096, 12)), self.contract)
        self.assertTrue(any('49152 B != RX_LENGTH 98304' in p for p in problems), problems)

    def test_polling_export_has_no_irq(self):
        problems = check(hardware_facts(synthetic_hwh(4096, 24, irq=False)), self.contract)
        self.assertTrue(any('IRQ_F2P' in p for p in problems), problems)

    def test_reads_hwh_from_xsa_zip(self):
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, 'w') as z:
            z.writestr('design.hwh', synthetic_hwh(4096, 24))
            z.writestr('design_smartconnect_0_0.hwh', b'<EDKSYSTEM/>')
        buffer.seek(0)
        self.assertEqual(hardware_facts(read_hwh(buffer))['packet_beats'], 4096)


@unittest.skipUnless(ACTIVE_XSA.is_file(), f'active export not found at {ACTIVE_XSA} (set RF_XSA)')
class ActiveExportTests(unittest.TestCase):
    def test_active_export_matches_firmware(self):
        facts = hardware_facts(read_hwh(ACTIVE_XSA))
        self.assertEqual(check(facts, firmware_contract()), [], facts)


if __name__ == '__main__':
    unittest.main()
