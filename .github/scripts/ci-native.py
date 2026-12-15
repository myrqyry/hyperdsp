"""Native HyperDSP qualification with all maintained DSP, Qt and LADSPA tests."""
import os
from pathlib import Path
import plistlib
import shutil
import sys
import tarfile

import native_caller as caller
import native_sdk as sdk
import native_ctest

SOURCE_PACKAGE = True

MODULE = 'hyperdsp'
DEPS = (
    ('jansson', 'https://codeload.github.com/akheron/jansson/tar.gz/refs/tags/v2.14.1', '979210eaffdffbcf54cfc34d047fccde13f21b529a381df26db871d886f729a4'),
    ('samplerate', 'https://codeload.github.com/libsndfile/libsamplerate/tar.gz/refs/tags/0.2.2', '16e881487f184250deb4fcb60432d7556ab12cb58caea71ef23960aec6c0405a'),
    ('ladspa', 'https://deb.debian.org/debian/pool/main/l/ladspa-sdk/ladspa-sdk_1.17.orig.tar.gz', 'd9d596171d93f9c226fcdb7e27c6f917422ac487efe2c05e0a18094df4268061'),
)


def test_inventory(root, target, version):
    required = (root / 'tests/ci-test-inventory.txt').read_text().splitlines()
    if target == 'linux-x86_64' or target.startswith('macos-'):
        required.append('speech-process')
    if target == 'linux-x86_64':
        required += ['clap-graph-catalog', 'clap-obs', 'clap-midi-obs',
                     'clap-native-midi-obs', 'clap-editor', 'lv2-core', 'lv2-probe',
                     'lv2-graph', 'lv2-graph-catalog', 'lv2-obs']
    elif target != 'windows-x64' and not target.startswith('macos-'):
        raise ValueError('Unsupported HyperDSP test target')
    return required


def configure(root, work, target, version):
    if target == 'linux-x86_64':
        prefix = Path(os.environ.get('OBS_CI_LOCAL_SDK') or work / 'obs-sdk/sdk')
        args = [f'-DOBS_INCLUDE_DIR={prefix}/include/obs', f'-DOBS_LIBRARY={prefix}/lib/libobs.so',
                f'-DOBS_FRONTEND_LIBRARY={prefix}/lib/libobs-frontend-api.so',
                '-DBUILD_TESTING=ON', '-DHYPERDSP_BUILD_BUILDER=ON', '-DHYPERDSP_BUILD_CLOCK_SYNC=ON',
                '-DHYPERDSP_REQUIRE_BUILDER=ON', '-DHYPERDSP_PACKAGE_LAYOUT=' + ('legacy' if version == '32.2.0' else 'modern')]
        if archive := os.environ.get('HYPERDSP_LOCAL_RETRO_ARCHIVE'):
            if os.environ.get('GITHUB_ACTIONS') == 'true':
                raise ValueError('Local archive override prohibited on hosted runners')
            args += [f'-DHYPERDSP_RETRO_RUNTIME_ARCHIVE={Path(archive).resolve(strict=True)}']
        return args
    deps = work / 'hyperdsp-deps'
    deps.mkdir()
    for name, url, sha in DEPS:
        archive = deps / (name + '.tar.gz')
        sdk.download(url, archive, sha)
        with tarfile.open(archive) as tar:
            tar.extractall(deps, members=[m for m in tar.getmembers() if not (m.issym() or m.islnk())], filter='data')
    return ['-DHYPERDSP_NATIVE_SDK=ON', '-DHYPERDSP_PORTABLE_DEPS=ON',
            '-DHYPERDSP_NATIVE_FIXTURE=ON', '-DHYPERDSP_REQUIRE_BUILDER=ON',
            '-DHYPERDSP_BUILD_BUILDER=ON', '-DHYPERDSP_BUILD_CLOCK_SYNC=ON', '-DBUILD_TESTING=ON',
            '-DHYPERDSP_PACKAGE_LAYOUT=modern', f'-DHYPERDSP_DEPS_ROOT={deps.as_posix()}',
            f'-DPython3_EXECUTABLE={Path(sys.executable).as_posix()}']


def runtime_env(work, target, version):
    obs = work / f'obs-studio-{version}'
    obs_deps, qt = sdk.dependency_dirs(obs, target, version)
    roots = [work / 'sdk', work / 'obs-build', obs_deps, qt]
    env = os.environ.copy()
    home = work / 'test-home'
    home.mkdir()
    for key in ('HOME', 'USERPROFILE', 'APPDATA', 'LOCALAPPDATA', 'XDG_CONFIG_HOME', 'XDG_CACHE_HOME', 'XDG_DATA_HOME'):
        path = home / key.lower()
        path.mkdir()
        env[key] = str(path)
    env.pop('HYPERDSP_AUDITION_TEST_SINK', None)
    env['QT_QPA_PLATFORM'] = sdk.qt_test_platform(qt, target)
    env['QT_PLUGIN_PATH'] = str(qt / 'plugins')
    if target == 'windows-x64':
        dirs = sorted({p.parent for r in roots for p in r.rglob('*.dll')})
        env['PATH'] = os.pathsep.join([*(str(p) for p in dirs), str(Path(sys.executable).parent), env.get('PATH', '')])
    else:
        dirs = sorted({p.parent for r in roots for p in r.rglob('*.dylib')})
        frameworks = sorted({p.parent for r in roots for p in r.rglob('*.framework') if p.is_dir()})
        env['DYLD_LIBRARY_PATH'] = os.pathsep.join(map(str, dirs))
        env['DYLD_FRAMEWORK_PATH'] = os.pathsep.join(map(str, frameworks))
    return env


def stage(root, installed, stage_root, target, version):
    work = installed.parent
    build = work / 'build'
    if target == 'linux-x86_64':
        binary, _, _ = caller.layout(stage_root, MODULE, target, version)
        shutil.copytree(installed, stage_root / MODULE, symlinks=True)
        if not binary.is_file():
            raise ValueError('Missing staged HyperDSP binary')
        return binary
    env = runtime_env(work, target, version)
    if target == 'windows-x64':
        manifest = build / 'runtime-dlls-RelWithDebInfo.txt'
        try:
            linked = [Path(line) for line in manifest.read_text().splitlines() if line.strip()]
        except FileNotFoundError as exc:
            raise ValueError(f'Missing CMake runtime DLL manifest: {manifest}') from exc
        module_dir = build / 'RelWithDebInfo'
        if not linked:
            raise ValueError(f'No linked runtime DLLs reported by CMake: {manifest}')
        for dll in linked:
            staged = module_dir / dll.name
            if not staged.is_file() or sdk.digest(staged) != sdk.digest(dll):
                raise ValueError(f'Wrong or missing test runtime DLL: {staged}')
        print('Windows linked test runtime DLLs: ' + ', '.join(p.name for p in linked), flush=True)
        # The package itself remains free of duplicated host SDK libraries.
        env['PATH'] = str(module_dir) + os.pathsep + env['PATH']
        # Test loading independently before running the full suite. Use a
        # fresh Python process so already-loaded Qt cannot mask dependencies.
        # LOAD_WITH_ALTERED_SEARCH_PATH includes the DLL directory and PATH,
        # matching the search used by libobs rather than ctypes defaults.
        sdk.run(sys.executable, '-c',
                'import ctypes,sys; ctypes.WinDLL(sys.argv[1], winmode=8); print("HYPERDSP_DLL_LOAD_PASS", flush=True)',
                module_dir / 'hyperdsp.dll', env=env)
    required = test_inventory(root, target, version)
    extra = ['--macos'] if target.startswith('macos') else []
    native_ctest.run(build, work / 'ctest-evidence', 'RelWithDebInfo', len(required),
                     required=required, exact_required=True, env=env)
    sdk.run(sys.executable, root / 'tests/verify-ci-report.py', work / 'ctest-evidence/ctest.xml', str(len(required)), *extra)
    binary, data, notice = caller.layout(stage_root, MODULE, target, version)
    suffix = '.exe' if target == 'windows-x64' else ''
    module = installed / ('hyperdsp.dll' if suffix else 'hyperdsp.so')
    if not suffix and not module.is_file():
        module = installed / 'hyperdsp.dylib'
    tools = ('hyperdsp-ladspa-probe'+suffix, 'hyperdsp-effects'+suffix, 'hyperdsp-clap-probe'+suffix, 'hyperdsp-audition-playback'+suffix, 'scan-ladspa.py', 'scan-clap.py')
    dep_root = work / 'hyperdsp-deps'
    assets = {'LICENSE': root/'LICENSE', 'data/LICENSE': root/'LICENSE',
              'data/licenses/jansson/LICENSE': dep_root/'jansson-2.14.1/LICENSE',
              'data/licenses/libsamplerate/LICENSE': dep_root/'libsamplerate-0.2.2/COPYING',
              'data/licenses/ladspa-sdk/LICENSE': dep_root/'ladspa_sdk_1.17/doc/COPYING',
              'tools/scan-ladspa.py': root/'tools/scan-ladspa.py',
              'tools/scan-clap.py': root/'tools/scan-clap.py',
              'data/licenses/clap/LICENSE': root/'third_party/clap/LICENSE',
              'data/licenses/clap/PROVENANCE.md': root/'third_party/clap/PROVENANCE.md'}
    for name in ('LICENSE', 'PROVENANCE.md'):
        assets['data/licenses/miniaudio/'+name] = root/'third_party/miniaudio'/name
    for path in (root/'examples/graphs').rglob('*.json'):
        assets['data/graphs/'+path.relative_to(root/'examples/graphs').as_posix()] = path
    runtime_line = next(line for line in (build/'CMakeCache.txt').read_text().splitlines()
                        if line.startswith('HYPERDSP_RETRO_RUNTIME_DIR:INTERNAL='))
    runtime = Path(runtime_line.split('=', 1)[1])
    for path in runtime.rglob('*'):
        if path.is_file():
            assets['data/retro-runtime/'+path.relative_to(runtime).as_posix()] = path
    if not (runtime/('espeak-ng'+suffix)).is_file():
        raise ValueError('Missing bundled Retro Speech renderer')
    for name in ('LICENSE', 'THIRD_PARTY_LICENSES.md', 'PROVENANCE.md'):
        assets['data/licenses/tms5220/'+name] = root/'third_party/tms5220'/name
    for name in ('COPYING.txt', 'PROVENANCE.md'):
        assets['data/licenses/fftconvolver/'+name] = root/'third_party/fftconvolver'/name
    for component, source_dir in (('emusc', 'emusc-effects'), ('runtime-headers', 'runtime-headers')):
        for name in ('COPYING', 'COPYING.LESSER', 'PROVENANCE.md'):
            assets[f'data/licenses/{component}/{name}'] = root/'third_party'/source_dir/name
    assets['data/licenses/opus/COPYING'] = build/'deps/opus-1.6.1-src/opus-1.6.1/COPYING'
    assets['data/licenses/opus/PROVENANCE.md'] = root/'third_party/opus/PROVENANCE.md'
    for name in ('LICENSE', 'PROVENANCE.md'):
        assets['data/licenses/ymfm/'+name] = root/'third_party/ymfm'/name
    for name in ('LICENSE', 'PROVENANCE.md'):
        assets['data/licenses/emu76489/'+name] = root/'third_party/emu76489'/name
    for name in ('COPYING', 'COPYING.LESSER', 'PROVENANCE.md'):
        assets['data/licenses/gme-chip/'+name] = root/'third_party/gme-chip'/name
    for component, names in (('resid', ('COPYING', 'PROVENANCE.md')), ('emu2212', ('LICENSE', 'PROVENANCE.md'))):
        for name in names:
            assets[f'data/licenses/{component}/{name}'] = root/'third_party'/component/name
    for name in ('License.txt', 'PROVENANCE.md'):
        assets['data/licenses/stella-tia/'+name] = root/'third_party/stella-tia'/name
    for name in ("LICENSE", "PROVENANCE.md"):
        assets["data/licenses/cvdsp/"+name] = root/"third_party/cvdsp"/name
    for component in ('dspark', 'nncomp', 'tinyexpr'):
        for name in ('LICENSE', 'PROVENANCE.md'):
            assets[f'data/licenses/{component}/{name}'] = root/'third_party'/component/name
    expected = {module, *(installed / name for name in assets), *(installed/'tools'/tool for tool in tools)}
    entries = list(installed.rglob('*'))
    if any(p.is_symlink() for p in entries) or {p for p in entries if p.is_file()} != expected:
        raise ValueError('Unexpected native install inventory')
    for name, source in assets.items():
        if sdk.digest(installed/name) != sdk.digest(source):
            raise ValueError('Changed package asset: '+name)
    binary.parent.mkdir(parents=True)
    shutil.copy2(module, binary)
    shutil.copytree(installed/'data', data)
    # macOS scanner discovers Resources/tools; Windows retains plugin-root/tools.
    tool_dir = data/'tools' if target.startswith('macos-') else notice.parent/'tools'
    shutil.copytree(installed/'tools', tool_dir)
    if not notice.exists():
        shutil.copy2(installed/'LICENSE', notice)
    if target.startswith('macos-'):
        (binary.parent.parent/'Info.plist').write_bytes(plistlib.dumps({'CFBundleExecutable': MODULE, 'CFBundleIdentifier': 'io.github.myrqyry.hyperdsp', 'CFBundleName': MODULE, 'CFBundlePackageType': 'BNDL', 'CFBundleVersion': '0.1.0'}))
        renderer = data/'retro-runtime'/'espeak-ng'
        sdk.run(*sdk.mac_arch_command(renderer, target))
        sdk.run('codesign', '--force', '--sign', '-', renderer)
        sdk.run('codesign', '--verify', '--strict', renderer)
        for tool in tools[:4]:
            sdk.run(*sdk.mac_arch_command(tool_dir/tool, target))
            sdk.run('codesign', '--force', '--sign', '-', tool_dir/tool)
            sdk.run('codesign', '--verify', '--strict', tool_dir/tool)
    # Exercise the staged binary, scanner and CLI, not just build-tree files.
    def find_one(name):
        matches = list(build.rglob(name))
        if len(matches) != 1:
            raise ValueError(f'Expected one {name}, got {matches}')
        return matches[0]
    amp = find_one('amp.dll' if suffix else 'amp.so')
    sdk.run(find_one('verify-catalog-obs'+suffix), binary, data, amp, env=env)
    voice_env = dict(env, ESPEAK_DATA_PATH='/nonexistent')
    if not suffix:
        voice_env['PATH'] = '/nonexistent'
    sdk.run(find_one('verify-retro-speech-obs'+suffix), binary, data, 'OFF', 'ON', env=voice_env)
    catalog = work/'stage-catalog.json'
    sdk.run(sys.executable, tool_dir/'scan-ladspa.py', '--probe', tool_dir/tools[0], '--output', catalog, amp, env=env)
    sdk.run(sys.executable, root/'tests/verify-library-cli.py', tool_dir/tools[1], catalog, env=env)
    clap = find_one('hyperdsp-clap-fixture.clap')
    sdk.run(sys.executable, root/'tests/verify-clap-probe.py', tool_dir/tools[2], clap, env=env)
    sdk.run(sys.executable, root/'tests/verify-clap-discovery.py', tool_dir/'scan-clap.py', tool_dir/tools[2], clap, env=env)
    sdk.run(sys.executable, root/'tests/verify-audition-playback.py', tool_dir/tools[3], env=env)
    print(f'Native package verified: {len([p for p in stage_root.rglob("*") if p.is_file()])} files; all {len(required)} tests and installed tools')
    return binary

def linux_test(root, work, build, binary, prefix, env, minimum, config):
    if not Path('/usr/lib/ladspa/amp.so').is_file():
        raise ValueError('Missing required LADSPA amplifier fixture')
    base = root / 'tests/ci-test-inventory.txt'
    required = test_inventory(root, 'linux-x86_64', None)
    extras = required[len(base.read_text().splitlines()):]
    sdk.run('xvfb-run', '-a', sys.executable, Path(native_ctest.__file__), 'run',
            '--build', build, '--output', work / 'ctest-evidence', '--config', config,
            '--minimum-tests', max(minimum, len(required)), '--required-file', base,
            *(arg for name in extras for arg in ('--extra-test', name)), env=env)
    sdk.run(sys.executable, root / 'tests/verify-ci-report.py', work / 'ctest-evidence/ctest.xml', str(minimum), '--linux')


def verify_archive(root, work, build, archive, version, env):
    sdk.run(sys.executable, root / 'tests/verify-ci-package.py', archive, build, version,
            work / 'extracted', env=env)


def source_export(root, archive, public_name):
    sdk.run('git', '-C', root, '-c', 'core.autocrlf=false', '-c', 'core.eol=lf', 'archive', '--format=tar.gz', '--prefix=' + public_name + '/',
            '-o', archive, 'HEAD', '--', '.', ':!.meristem', ':!.agents', ':!AGENTS.md', ':!ACTIVE_WORK.md')
