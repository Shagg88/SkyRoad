"""Find the latest stable release of every SDK dependency and update our SDK copy to it.

  python deps_update.py check  <work dir>            -> deps.json + deps-report.txt (pinned vs latest)
  python deps_update.py apply  <work dir> <sdk dir>  -> edits sdk/cmake/XbeRecomp.cmake GIT_TAGs and refreshes
                                                        the vendored headers from shallow clones at the new tags
Uses git (ls-remote, clone --depth 1). Only files inside <sdk dir> are changed."""
import json, os, re, shutil, subprocess, sys

GIT = r'C:\Program Files\Git\cmd\git.exe'
# name, repository, how its version is pinned, tag pattern, constraint
DEPS = [
    ('zydis', 'https://github.com/zyantific/zydis.git', 'cmake', r'^v(\d+)\.(\d+)\.(\d+)$', None),
    ('tomlplusplus', 'https://github.com/marzer/tomlplusplus.git', 'cmake', r'^v(\d+)\.(\d+)\.(\d+)$', None),
    ('imgui', 'https://github.com/ocornut/imgui.git', 'cmake', r'^v(\d+)\.(\d+)(?:\.(\d+))?$', None),
    ('SDL3', 'https://github.com/libsdl-org/SDL.git', 'cmake', r'^release-(\d+)\.(\d+)\.(\d+)$', 3),
    ('glslang', 'https://github.com/KhronosGroup/glslang.git', 'cmake', r'^(\d+)\.(\d+)\.(\d+)$', None),
    ('vulkan-headers', 'https://github.com/KhronosGroup/Vulkan-Headers.git', 'vendored:third_party/vulkan/include', r'^v(\d+)\.(\d+)\.(\d+)$', None),
    ('fidelityfx', 'https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK.git', 'vendored:third_party/ffx', r'^v(\d+)\.(\d+)(?:\.(\d+))?$', None),
    ('streamline', 'https://github.com/NVIDIAGameWorks/Streamline.git', 'vendored:third_party/streamline', r'^v(\d+)\.(\d+)\.(\d+)$', None),
    ('stb', 'https://github.com/nothings/stb.git', 'vendored:runtime/gpu/stb', None, None),
]


def git(*a, cwd=None):
    r = subprocess.run([GIT, *a], cwd=cwd, capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(f'git {" ".join(a[:3])}: {r.stderr.strip()[:300]}')
    return r.stdout


def latest(url, pat, major):
    if pat is None:
        return 'HEAD', git('ls-remote', url, 'HEAD').split()[0][:12]
    best = None
    for line in git('ls-remote', '--tags', '--refs', url).splitlines():
        tag = line.split('refs/tags/')[-1]
        m = re.match(pat, tag)
        if not m:
            continue
        v = tuple(int(x or 0) for x in m.groups())
        if major is not None and v[0] != major:
            continue
        if best is None or v > best[0]:
            best = (v, tag)
    return best[1], None


def pinned(sdk, name, kind):
    if kind == 'cmake':
        t = open(os.path.join(sdk, 'cmake', 'XbeRecomp.cmake'), encoding='utf-8').read()
        m = re.search(r'FetchContent_Declare\(' + re.escape(name) + r'\s.*?GIT_TAG\s+(\S+)', t)
        return m.group(1) if m else '?'
    path = os.path.join(sdk, kind.split(':', 1)[1])
    if 'vulkan' in path:
        t = open(os.path.join(path, 'vulkan', 'vulkan_core.h'), encoding='utf-8', errors='replace').read()
        v = re.search(r'#define VK_HEADER_VERSION (\d+)', t)
        c = re.search(r'#define VK_HEADER_VERSION_COMPLETE VK_MAKE_API_VERSION\(\d+, (\d+), (\d+)', t)
        return f'v{c.group(1)}.{c.group(2)}.{v.group(1)}' if v and c else '?'
    if 'streamline' in path:
        t = open(os.path.join(path, 'sl_version.h'), encoding='utf-8', errors='replace').read()
        n = [re.search(rf'#define SL_VERSION_{k} (\d+)', t) for k in ('MAJOR', 'MINOR', 'PATCH')]
        return 'v' + '.'.join(x.group(1) for x in n) if all(n) else '?'
    if 'stb' in path:
        t = open(os.path.join(path, 'stb_image.h'), encoding='utf-8', errors='replace').read(300)
        m = re.search(r'v(\d+\.\d+)', t)
        return f'stb_image v{m.group(1)}' if m else '?'
    return '(headers)'


def check(work, sdk):
    out, rep = [], []
    for name, url, kind, pat, major in DEPS:
        try:
            tag, head = latest(url, pat, major)
            try:
                cur = pinned(sdk, name, kind)
            except Exception as e:
                cur = f'? ({e.__class__.__name__})'
            out.append({'name': name, 'url': url, 'kind': kind, 'pinned': cur, 'latest': tag, 'head': head})
            rep.append(f'{name:<15} pinned {cur:<22} latest {tag}{" " + head if head else ""}')
        except Exception as e:
            out.append({'name': name, 'url': url, 'kind': kind, 'error': str(e)})
            rep.append(f'{name:<15} ERROR {e}')
    json.dump(out, open(os.path.join(work, 'deps.json'), 'w'), indent=1)
    open(os.path.join(work, 'deps-report.txt'), 'w').write('\n'.join(rep) + '\n')
    print('\n'.join(rep))


def apply(work, sdk):
    deps = json.load(open(os.path.join(work, 'deps.json')))
    cm = os.path.join(sdk, 'cmake', 'XbeRecomp.cmake')
    text = open(cm, encoding='utf-8').read()
    for d in deps:
        if 'error' in d:
            print(f'{d["name"]}: skipped (lookup failed)')
            continue
        if d['kind'] == 'cmake':
            new = re.sub(r'(FetchContent_Declare\(' + re.escape(d['name']) + r'\s.*?GIT_TAG\s+)(\S+)',
                         lambda m: m.group(1) + d['latest'], text, count=1)
            print(f'{d["name"]}: {d["pinned"]} -> {d["latest"]}' + ('' if new != text else ' (unchanged)'))
            text = new
            continue
        # vendored headers: clone at the tag, copy over every file we carry that the clone also has
        dest = os.path.join(sdk, d['kind'].split(':', 1)[1])
        src = os.path.join(work, 'src', d['name'])
        if os.path.exists(src):
            def unlock(fn, path, _):  # git marks its object files read-only on Windows
                os.chmod(path, 0o666); fn(path)
            shutil.rmtree(src, onerror=unlock)
        args = ['clone', '-q', '--depth', '1'] + ([] if d['latest'] == 'HEAD' else ['--branch', d['latest']]) + [d['url'], src]
        git(*args)
        index = {}
        for root, _, files in os.walk(src):
            if '.git' in root:
                continue
            for f in files:
                index.setdefault(f.lower(), []).append(os.path.join(root, f))
        changed = same = 0
        missing = []
        for root, _, files in os.walk(dest):
            for f in files:
                if not f.endswith(('.h', '.hpp', '.inl')):
                    continue
                mine = os.path.join(root, f)
                rel = os.path.relpath(mine, dest).replace('\\', '/')
                cands = index.get(f.lower(), [])
                # prefer the candidate whose path ends with the same relative path
                cands.sort(key=lambda c: (not c.replace('\\', '/').endswith(rel), len(c)))
                if not cands:
                    missing.append(rel)
                    continue
                a, b = open(mine, 'rb').read(), open(cands[0], 'rb').read()
                if a == b:
                    same += 1
                else:
                    shutil.copyfile(cands[0], mine)
                    changed += 1
        # new files the release added beside ours (Vulkan grows new headers)
        added = 0
        if d['name'] == 'vulkan-headers':
            for sub in ('vulkan', 'vk_video'):
                s = os.path.join(src, 'include', sub)
                for f in os.listdir(s) if os.path.isdir(s) else []:
                    if f in ('vulkan_core.h', 'vk_platform.h', 'vulkan.h', 'vulkan_win32.h') or sub == 'vk_video':
                        t = os.path.join(dest, sub, f)
                        if f.endswith('.h') and not os.path.exists(t):
                            shutil.copyfile(os.path.join(s, f), t)
                            added += 1
        print(f'{d["name"]}: {d.get("pinned")} -> {d["latest"]}{" " + d["head"] if d.get("head") else ""}: '
              f'{changed} files updated, {same} unchanged, {added} added, not in the release: {missing or "none"}')
    open(cm, 'w', encoding='utf-8').write(text)


if __name__ == '__main__':
    mode, work = sys.argv[1], sys.argv[2]
    sdk = sys.argv[3] if len(sys.argv) > 3 else r'C:\CrimsonSkies-Recomp\sdk'
    os.makedirs(work, exist_ok=True)
    {'check': check, 'apply': apply}[mode](work, sdk)
