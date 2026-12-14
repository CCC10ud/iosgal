#!/usr/bin/env python3
"""Build the audio decoder test binary (libopus + stb_vorbis + engine audio).

This mirrors tools/build_opus_ios.sh: the same vendored source list
(native/ThirdParty/opus/opus_sources.txt) is compiled here on the host with
MSVC/clang so the decoder can be verified locally, and on CI with clang for
arm64. If the two builds ever disagree, the source list is what keeps them
honest.
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OPUS = os.path.join(ROOT, "native", "ThirdParty", "opus")
STB = os.path.join(ROOT, "native", "ThirdParty", "stb_vorbis.c")
AUDIO = os.path.join(ROOT, "native", "Engine", "Audio")
TESTS = os.path.join(ROOT, "native", "Tests")

# Files that build command-line tools instead of the library.
DEMO_SOURCES = {
    "src/opus_compare.c",
    "src/opus_demo.c",
    "src/repacketizer_demo.c",
    "celt/opus_custom_demo.c",
}


def opus_sources():
    manifest = os.path.join(OPUS, "opus_sources.txt")
    out = []
    with open(manifest, encoding="utf-8") as fh:
        for line in fh:
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            if line in DEMO_SOURCES:
                continue
            out.append(os.path.join(OPUS, line.replace("/", os.sep)))
    return out


def check_unique_basenames(paths):
    """Object files are named after the source basename by both cl and cc.

    A duplicate basename silently overwrites another object and shows up as an
    unrelated 'unresolved external symbol' at link time -- exactly how
    silk/resampler.c and our own Resampler.cpp collided once. Fail loudly.
    """
    seen = {}
    for p in paths:
        stem = os.path.splitext(os.path.basename(p))[0].lower()
        seen.setdefault(stem, []).append(p)
    dupes = {k: v for k, v in seen.items() if len(v) > 1}
    if dupes:
        msg = ["源文件 basename 冲突（对象文件会互相覆盖）："]
        for k, v in sorted(dupes.items()):
            msg.append("  " + k + ": " + ", ".join(os.path.relpath(x, ROOT) for x in v))
        return msg
    return []


def audio_sources():
    return [
        os.path.join(AUDIO, "OggReader.cpp"),
        os.path.join(AUDIO, "OpusTrack.cpp"),
        os.path.join(AUDIO, "VorbisTrack.cpp"),
        os.path.join(AUDIO, "SliLoop.cpp"),
        os.path.join(AUDIO, "AudioSystem.cpp"),
        os.path.join(AUDIO, "AudioResampler.cpp"),
        os.path.join(TESTS, "audio_test.cpp"),
    ]


def engine_sources():
    """Engine translation layer needed by the wiring test.

    The wiring test pushes a real script through KagRuntime and translates a
    real .scn, so it needs the same engine objects verify_native compiles --
    plus zlib, because XP3Archive decompresses on read.
    """
    engine = os.path.join(ROOT, "native", "Engine")
    return [
        os.path.join(AUDIO, "OggReader.cpp"),
        os.path.join(AUDIO, "OpusTrack.cpp"),
        os.path.join(AUDIO, "VorbisTrack.cpp"),
        os.path.join(AUDIO, "SliLoop.cpp"),
        os.path.join(AUDIO, "AudioSystem.cpp"),
        os.path.join(AUDIO, "AudioResampler.cpp"),
        os.path.join(engine, "XP3Archive.cpp"),
        os.path.join(engine, "KagEngine.cpp"),
        os.path.join(engine, "ScnEngine.cpp"),
        os.path.join(engine, "CharacterSprite.cpp"),
        os.path.join(engine, "SpriteLoader.cpp"),
        os.path.join(TESTS, "audio_wiring_test.cpp"),
    ]


def include_flags(prefix_style, with_zlib_shim=False):
    dirs = [OPUS, os.path.join(OPUS, "include"), os.path.join(OPUS, "celt"),
            os.path.join(OPUS, "silk"), os.path.join(OPUS, "silk", "fixed"),
            os.path.join(OPUS, "silk", "float"),
            os.path.join(ROOT, "native", "Engine", "Audio"),
            os.path.join(ROOT, "native", "Engine"),
            os.path.join(ROOT, "native", "ThirdParty")]
    if with_zlib_shim:
        # Windows-only shim header for zlib.h (the real one ships with the SDK
        # on macOS, so it must not shadow anything there).
        dirs.insert(0, os.path.join(ROOT, "native", "Tests", "include"))
    return [prefix_style + d for d in dirs]


def build(cc, out_dir, log=print, win=False, cpp_sources=None, exe_name="audio_test",
          objdir_name="audio-obj"):
    """Compile everything into out_dir and return the test executable path.

    cpp_sources defaults to the decoder test; the wiring test passes its own
    list (engine + bridge-visible code) while reusing the already compiled
    codec objects, so libopus is only ever compiled once per run.
    """
    kind, cc_cmd = cc
    objdir = os.path.join(out_dir, objdir_name)
    os.makedirs(objdir, exist_ok=True)
    exe = os.path.join(out_dir, exe_name + (".exe" if win else ""))
    if cpp_sources is None:
        cpp_sources = audio_sources()

    dupes = check_unique_basenames(opus_sources() + [STB] + cpp_sources)
    if dupes:
        for line in dupes:
            log(line)
        return None

    if kind == "msvc":
        cl, msvc_root = cc_cmd
        import verify_native as V
        env = V.msvc_env(cl, msvc_root, out_dir)
        if not env:
            log("音频构建失败: 找不到 Windows SDK 库目录")
            return None
        common = ["/nologo", "/c", "/O2", "/W0", "/DUSE_ALLOCA", "/DOPUS_BUILD",
                  "/DHAVE_LRINT", "/DHAVE_LRINTF", "/D_CRT_SECURE_NO_WARNINGS",
                  "/utf-8"] + include_flags("/I", with_zlib_shim=win)
        objs = []
        for src in opus_sources() + [STB]:
            stem = os.path.splitext(os.path.basename(src))[0]
            obj = os.path.join(objdir, stem + ".obj")
            objs.append(obj)
            if os.path.isfile(obj) and os.path.getmtime(obj) >= os.path.getmtime(src):
                continue
            cmd = [cl] + common + [src, "/Fo" + obj]
            r = subprocess.run(cmd, capture_output=True, env=env)
            if r.returncode != 0:
                log("音频 C 源编译失败 " + src + ":\n" + (r.stdout or b"").decode("utf-8", "replace")[-2000:]
                    + (r.stderr or b"").decode("utf-8", "replace")[-2000:])
                return None
        cxx = [cl, "/nologo", "/EHsc", "/std:c++14", "/O2", "/W1", "/utf-8",
               "/D_CRT_SECURE_NO_WARNINGS"] + include_flags("/I", with_zlib_shim=win)
        csources = list(cpp_sources)
        if win:
            # XP3Archive needs uncompress(); the engine-only builds use this
            # forwarding stub on Windows instead of linking a zlib import lib.
            csources.append(os.path.join(TESTS, "win32_zlib_stub.cpp"))
        cmd = cxx + csources + objs + ["/Fe:" + exe, "/Fo:" + objdir + "\\"]
        r = subprocess.run(cmd, capture_output=True, env=env)
        if r.returncode != 0:
            log("音频测试链接失败:\n" + (r.stdout or b"").decode("utf-8", "replace")[-3000:]
                + (r.stderr or b"").decode("utf-8", "replace")[-3000:])
            return None
        if win:
            import verify_native as V
            dll = V.find_zlib_dll()
            if dll:
                import shutil
                shutil.copyfile(dll, os.path.join(out_dir, "zlib1.dll"))
        return exe

    # gnu/clang: compile C sources one by one (they are C, not C++), then link.
    cflags = ["-c", "-O2", "-w", "-DUSE_ALLOCA", "-DOPUS_BUILD", "-DHAVE_LRINT",
              "-DHAVE_LRINTF"] + include_flags("-I", with_zlib_shim=win)
    objs = []
    for src in opus_sources() + [STB]:
        obj = os.path.join(objdir, os.path.splitext(os.path.basename(src))[0] + ".o")
        objs.append(obj)
        if os.path.isfile(obj) and os.path.getmtime(obj) >= os.path.getmtime(src):
            continue
        r = subprocess.run(list(cc_cmd) + cflags + [src, "-o", obj], capture_output=True)
        if r.returncode != 0:
            log("音频 C 源编译失败 " + src + ":\n" +
                (r.stdout or b"").decode("utf-8", "replace")[-1500:] +
                (r.stderr or b"").decode("utf-8", "replace")[-1500:])
            return None
    extra = []
    if win:
        extra.append(os.path.join(TESTS, "win32_zlib_stub.cpp"))
        extra += ["-I", os.path.join(ROOT, "native", "Tests", "include")]
        # M299b：AudioSystem 用 std::mutex；mingw-clang 不默认链 winpthreads，
        # 链接会报 undefined reference to pthread_mutex_lock（MSVC 分支不需要）。
        extra.append("-pthread")
    elif not win:
        extra.append("-lz")
    cmd = (list(cc_cmd) + ["-std=c++14", "-O2", "-w"] + include_flags("-I", with_zlib_shim=win) +
           list(cpp_sources) + extra + objs + ["-o", exe])
    r = subprocess.run(cmd, capture_output=True)
    if r.returncode != 0:
        log("音频测试链接失败:\n" + (r.stdout or b"").decode("utf-8", "replace")[-3000:] +
            (r.stderr or b"").decode("utf-8", "replace")[-3000:])
        return None
    return exe


def build_wiring(cc, out_dir, log=print, win=False):
    """Build audio_wiring_test in the same out_dir, reusing codec objects."""
    return build(cc, out_dir, log=log, win=win, cpp_sources=engine_sources(),
                 exe_name="audio_wiring_test", objdir_name="audio-obj")


if __name__ == "__main__":
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import verify_native as V
    import tempfile
    cc = V.compiler()
    if not cc:
        print("SKIP: 没有可用编译器")
        sys.exit(3)
    with tempfile.TemporaryDirectory() as tmp:
        exe = build(cc, tmp, win=(os.name == "nt"))
        print("exe:", exe)

