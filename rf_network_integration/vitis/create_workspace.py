"""Create a fresh Vitis 2025.1 workspace for rf_network from files tracked in this repo.

Run with Vitis' own Python (not system python):

    vitis -s vitis/create_workspace.py [workspace_dir]

Default workspace_dir is rf_network_integration/vitis_workspace. The directory
must not exist yet; nothing is ever deleted. Afterwards open it in the Vitis IDE
(File > Open Workspace) and use Build / Run on the rf_network component.

What it builds:
  * platform rf_probe_platform from hardware/eclypse_test_wrapper.xsa (Oct 21
    export, sha256 9324c3b1...: DMA S2MM interrupt on IRQ_F2P[0])
  * domain standalone_ps7_cortexa9_0 with lwip220 + xiltimer settings the
    firmware needs (DHCP, 2048 pbufs, SCU sleep timer, TTC0 tick timer)
  * app rf_network from the lwip_echo_server template, with every file of
    firmware/src copied over the template sources
  * rf_network/_ide/launch.json that programs this platform's bitstream
"""
import hashlib
import json
import shutil
import sys
from pathlib import Path

import vitis

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent                       # rf_network_integration
XSA = ROOT / 'hardware' / 'eclypse_test_wrapper.xsa'
FIRMWARE = ROOT / 'firmware' / 'src'
LAUNCH = HERE / 'launch.json'
PLATFORM = 'rf_probe_platform'
DOMAIN = 'standalone_ps7_cortexa9_0'
APP = 'rf_network'

# (option, parameter, value, library); values copied from the working BSP.
BSP_SETTINGS = [
    ('lib', 'XILTIMER_en_interval_timer', 'true', 'xiltimer'),
    ('lib', 'XILTIMER_sleep_timer', 'ps7_scutimer_0', 'xiltimer'),
    ('lib', 'XILTIMER_tick_timer', 'ps7_ttc_0', 'xiltimer'),
    ('lib', 'lwip220_dhcp', 'true', 'lwip220'),
    ('lib', 'lwip220_lwip_dhcp_does_acd_check', 'true', 'lwip220'),
    ('lib', 'lwip220_pbuf_pool_size', '2048', 'lwip220'),
]


def fail(message):
    print(f'ERROR: {message}')
    vitis.dispose()
    sys.exit(1)


def main():
    workspace = Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / 'vitis_workspace').resolve()
    if workspace.exists():
        fail(f'{workspace} already exists; pick a new directory (nothing is overwritten)')

    expected = (ROOT / 'hardware' / 'eclypse_test_wrapper.xsa.sha256').read_text().split()[0]
    actual = hashlib.sha256(XSA.read_bytes()).hexdigest()
    if actual != expected:
        fail(f'{XSA} sha256 {actual} != {expected}. If this is a Git LFS pointer, run: git lfs pull')

    client = vitis.create_client()
    client.set_workspace(str(workspace))

    print(f'== platform {PLATFORM} from {XSA.name}')
    platform = client.create_platform_component(
        name=PLATFORM, hw_design=str(XSA), os='standalone', cpu='ps7_cortexa9_0', domain_name=DOMAIN)
    domain = platform.get_domain(DOMAIN)
    domain.set_lib('lwip220')
    for option, param, value, lib in BSP_SETTINGS:
        domain.set_config(option, param, value, lib)
    platform.build()

    xpfm = client.find_platform_in_repos(PLATFORM)
    print(f'== app {APP} on {xpfm}')
    app = client.create_app_component(name=APP, platform=xpfm, domain=DOMAIN, template='lwip_echo_server')

    # Tracked firmware replaces the template sources (UserConfig.cmake selects
    # which .c files are compiled; the unused template files are left alone).
    src = workspace / APP / 'src'
    for f in sorted(FIRMWARE.iterdir()):
        if f.is_file():
            shutil.copy2(f, src / f.name)

    ide = workspace / APP / '_ide'
    ide.mkdir(exist_ok=True)
    launch = json.loads(LAUNCH.read_text())
    setup = launch['configurations'][0]['targetSetup']
    setup['zynqInitialization']['usingPs7Init']['ps7InitTclFile'] = (
        '${workspaceFolder}/' + PLATFORM + '/export/' + PLATFORM + '/hw/ps7_init.tcl')
    (ide / 'launch.json').write_text(json.dumps(launch, indent='\t') + '\n')

    print(f'== build {APP}')
    app.build()
    elf = workspace / APP / 'build' / f'{APP}.elf'
    if not elf.is_file():
        fail(f'build finished without {elf}')
    print(f'\nDone. ELF: {elf}')
    print(f'Open {workspace} in the Vitis IDE, then Build / Run rf_network.')
    vitis.dispose()


main()
