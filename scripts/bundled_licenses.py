#!/usr/bin/env python3
"""Stage license notices of the non-Qt libraries bundled in the Linux AppImage.

linuxdeploy copies shared libraries from the build system. This script finds the system
package of every bundled library and plugin, copies the package's license texts into
``third-party/`` and writes ``THIRD-PARTY-NOTICES.md`` with versions and source locations.
Qt itself is covered by qt_licenses.py. Supports Arch Linux (pacman) and Debian/Ubuntu (dpkg).
"""

import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess

# Arch のライセンス欄が SPDX 形式でないパッケージは、上流の表記で補う（libasyncns・libidn2 は上流の
# ヘッダー、ほかは同じパッケージの 2026 年の Arch の表記）。古いリポジトリ（Arch Linux Archive）では
# 表記が古いものが多い。キーは (パッケージ名, 元の表記) とし、表記が変わったら補正しない。
LICENSE_OVERRIDES = {
    ("libasyncns", "LGPL"): "LGPL-2.1-or-later",
    ("libidn2", "GPL2  LGPL3"): "LGPL-3.0-or-later OR GPL-2.0-or-later",
    ("fcitx5-qt", "GPL"): "LGPL-2.1-or-later  BSD-3-Clause  GPL-2.0-or-later",
    ("libsodium", "custom:ISC"): "ISC",
    ("qtkeychain-qt6", "BSD"): "BSD-3-Clause",
    ("keyutils", "GPL2  LGPL2.1"): "GPL-2.0-or-later  LGPL-2.1-or-later",
    ("lame", "LGPL"): "LGPL-2.0-only",
    ("libpulse", "LGPL"): "LGPL-2.1-or-later",
    ("libunistring", "GPL"): "GPL-2.0-or-later  LGPL-3.0-or-later",
    ("mpg123", "LGPL2.1"): "LGPL-2.1-only",
    ("flac", "BSD  GPL"): "BSD-3-Clause  GPL-2.0-or-later",
    ("gcc-libs", "GPL-3.0-with-GCC-exception  GFDL-1.3-or-later"):
        "GPL-3.0-or-later WITH GCC-exception-3.1  GFDL-1.3-or-later",
}
# パッケージに含まれない文書（実際の著作権表示を付けた BSD の本文など）を、ここから加える。
EXTRA_TEXTS = Path(__file__).resolve().parent / "license-texts"
# GPL 系の本文はパッケージ固有の文書に含まれないことが多いので、共通の本文が見つからなければ止める。
# 古い表記（GPL・GPL2・LGPL2.1 など）も対象にする。
COPYLEFT = re.compile(r"(A|L)?GPL")
OPERATORS = {"AND", "OR", "WITH"}
COMMON_LICENSE_REF = re.compile(r"/usr/share/common-licenses/([A-Za-z0-9.+-]+)")


def license_expression(name, field):
    return LICENSE_OVERRIDES.get((name, field), field)


def is_qt_package(name):
    """Qt packages are covered by the Qt notices (qt_licenses.py)."""
    base = name.split(":", 1)[0]
    return base.startswith(("qt6-", "libqt6", "qml6-"))


def license_ids(expression):
    """SPDX identifiers and exceptions named in a license expression."""
    return [token for token in re.findall(r"[A-Za-z0-9][A-Za-z0-9.+-]*", expression)
            if token not in OPERATORS]


def _load_ldconfig_cache(runner):
    cache = {}
    for line in runner("ldconfig", "-p").splitlines():
        match = re.match(r"\s+(\S+) \(([^)]*)\) => (\S+)", line)
        if match and ("x86-64" in match[2] or "AArch64" in match[2]):
            cache.setdefault(match[1], Path(match[3]))
    return cache


class Pacman:
    """Package queries on Arch Linux."""

    distro_label = "Arch Linux"
    licenses = Path("/usr/share/licenses")

    def __init__(self, qt_plugins):
        if shutil.which("pacman") is None:
            raise ValueError("Bundled library notices need pacman (Arch Linux) or dpkg-query (Debian/Ubuntu)")
        self.qt_plugins = qt_plugins
        self.cache = _load_ldconfig_cache(self.run)

    @staticmethod
    def run(*command):
        environment = dict(os.environ, LANG="C", LC_ALL="C")
        return subprocess.run(command, check=True, capture_output=True, text=True,
                              env=environment).stdout

    def host_path(self, bundled, appdir):
        """The system file that linuxdeploy copied to ``bundled``."""
        relative = bundled.relative_to(appdir / "usr")
        if relative.parts[0] == "plugins":
            candidates = [self.qt_plugins / Path(*relative.parts[1:])]
        else:
            # 一部の内部ライブラリ（libpulsecommon など）はサブディレクトリにある。
            candidates = [self.cache.get(bundled.name), Path("/usr/lib") / bundled.name,
                          *sorted(Path("/usr/lib").glob("*/" + bundled.name))]
        for candidate in candidates:
            if candidate and candidate.is_file():
                return candidate
        raise ValueError(f"Cannot find the system file of {relative}")

    def owners(self, paths):
        owners = {}
        for line in self.run("pacman", "-Qo", *map(str, paths)).splitlines():
            match = re.match(r"(\S+) is owned by (\S+) (\S+)$", line)
            if match:
                owners[Path(match[1])] = match[2]
        return owners

    def package(self, name):
        fields = {}
        for line in self.run("pacman", "-Qi", name).splitlines():
            key, separator, value = line.partition(":")
            if separator and not line.startswith(" "):
                fields[key.strip()] = value.strip()
        version = fields["Version"]
        base = name
        desc = Path("/var/lib/pacman/local") / f"{name}-{version}" / "desc"
        if desc.is_file():
            lines = desc.read_text(encoding="utf-8").splitlines()
            if "%BASE%" in lines:
                base = lines[lines.index("%BASE%") + 1]
        return {"version": version, "license": fields["Licenses"], "url": fields.get("URL", ""),
                "source": "https://gitlab.archlinux.org/archlinux/packaging/packages/"
                          f"{base}/-/tree/{version.replace(':', '-')}"}

    def license_files(self, name):
        directory = self.licenses / name
        return sorted(p for p in directory.iterdir() if p.is_file()) if directory.is_dir() else []

    def spdx_text(self, identifier):
        for candidate in (self.licenses / "spdx" / f"{identifier}.txt",
                          self.licenses / "spdx" / "exceptions" / f"{identifier}.txt"):
            if candidate.is_file():
                return candidate
        return None


class Dpkg:
    """Package queries on Debian / Ubuntu (M17: enables CI Ubuntu + Qt 6.12 LTS packaging)."""

    distro_label = "Debian/Ubuntu"
    doc_root = Path("/usr/share/doc")
    common_licenses = Path("/usr/share/common-licenses")

    def __init__(self, qt_plugins):
        if shutil.which("dpkg-query") is None:
            raise ValueError("Bundled library notices need dpkg-query (Debian/Ubuntu) or pacman (Arch Linux)")
        self.qt_plugins = qt_plugins
        self.qt_lib_dir = qt_plugins.parent / "lib" if qt_plugins else None
        self.cache = _load_ldconfig_cache(self.run)

    @staticmethod
    def run(*command):
        environment = dict(os.environ, LANG="C", LC_ALL="C")
        return subprocess.run(command, check=True, capture_output=True, text=True,
                              env=environment).stdout

    def _is_in_qt_prefix(self, candidate):
        try:
            resolved = candidate.resolve()
        except OSError:
            return False
        for root in (self.qt_plugins, self.qt_lib_dir):
            if root is not None:
                try:
                    resolved.relative_to(root.resolve())
                    return True
                except (OSError, ValueError):
                    pass
        return False

    def host_path(self, bundled, appdir):
        """The system file (or Qt SDK / /usr/local file) that linuxdeploy copied to ``bundled``."""
        relative = bundled.relative_to(appdir / "usr")
        if relative.parts[0] == "plugins":
            candidates = [self.qt_plugins / Path(*relative.parts[1:])]
        else:
            candidates = []
            if self.qt_lib_dir is not None:
                candidates.append(self.qt_lib_dir / bundled.name)
            candidates.extend([
                self.cache.get(bundled.name),
                Path("/usr/local/lib") / bundled.name,
                Path("/usr/lib/x86_64-linux-gnu") / bundled.name,
                Path("/lib/x86_64-linux-gnu") / bundled.name,
                Path("/usr/lib/aarch64-linux-gnu") / bundled.name,
                Path("/lib/aarch64-linux-gnu") / bundled.name,
                Path("/usr/lib") / bundled.name,
                *sorted(Path("/usr/lib/x86_64-linux-gnu").glob("*/" + bundled.name)),
                *sorted(Path("/usr/lib").glob("*/" + bundled.name)),
            ])
        for candidate in candidates:
            if candidate and candidate.is_file():
                return candidate
        raise ValueError(f"Cannot find the system file of {relative}")

    def _dpkg_search_one(self, path):
        """Query dpkg -S for ``path``, trying usrmerge (/usr/lib <-> /lib) and realpath variants."""
        attempts = [path]
        raw = str(path)
        if raw.startswith("/usr/lib/"):
            attempts.append(Path(raw[len("/usr"):]))
        elif raw.startswith("/lib/"):
            attempts.append(Path("/usr" + raw))
        try:
            resolved = path.resolve()
            if resolved not in attempts:
                attempts.append(resolved)
                rraw = str(resolved)
                if rraw.startswith("/usr/lib/"):
                    attempts.append(Path(rraw[len("/usr"):]))
        except OSError:
            pass
        for candidate in attempts:
            res = subprocess.run(
                ["dpkg-query", "-S", str(candidate)],
                capture_output=True,
                text=True,
                env=dict(os.environ, LANG="C", LC_ALL="C"),
                check=False,
            )
            if res.returncode == 0:
                for line in res.stdout.splitlines():
                    pkg_part, sep, _ = line.partition(":")
                    if sep and pkg_part.strip():
                        # Handle multiarch pkg:amd64 -> take first package before comma
                        first = pkg_part.split(",")[0].strip()
                        return first
        return None

    def owners(self, paths):
        owners = {}
        for path in paths:
            if self._is_in_qt_prefix(path):
                owners[path] = "qt6-sdk"
                continue
            # Self-built libsodium in /usr/local/lib (release.yml builds 1.0.22 from upstream source)
            if path.name.startswith("libsodium.so") and str(path).startswith("/usr/local/"):
                owners[path] = "libsodium"
                continue
            pkg = self._dpkg_search_one(path)
            if pkg:
                owners[path] = pkg
        return owners

    def _copyright_path(self, name):
        base = name.split(":", 1)[0]
        for candidate in (self.doc_root / name / "copyright", self.doc_root / base / "copyright"):
            if candidate.is_file():
                return candidate
        return None

    @staticmethod
    def _extract_licenses_from_copyright(text):
        found = []
        for line in text.splitlines():
            if line.startswith("License:"):
                expr = line.partition(":")[2].strip()
                if expr and expr not in found:
                    found.append(expr)
        return "  ".join(found) if found else "See copyright file"

    def package(self, name):
        if name == "libsodium" and self._copyright_path(name) is None:
            ver = "1.0.22"
            if shutil.which("pkg-config"):
                res = subprocess.run(["pkg-config", "--modversion", "libsodium"], capture_output=True, text=True, check=False)
                if res.returncode == 0 and res.stdout.strip():
                    ver = res.stdout.strip()
            return {
                "version": ver,
                "license": "ISC",
                "url": "https://libsodium.org",
                "source": f"https://github.com/jedisct1/libsodium/releases/tag/{ver}-RELEASE",
            }
        raw = self.run(
            "dpkg-query",
            "-W",
            "-f=${Version}\t${source:Package}\t${source:Version}\t${Homepage}\n",
            name,
        ).strip()
        parts = raw.split("\t")
        version = parts[0] if len(parts) > 0 else "unknown"
        src_pkg = parts[1] if len(parts) > 1 and parts[1] else name.split(":", 1)[0]
        homepage = parts[3] if len(parts) > 3 else ""
        cp = self._copyright_path(name)
        lic = self._extract_licenses_from_copyright(cp.read_text(encoding="utf-8", errors="replace")) if cp else "See copyright file"
        return {
            "version": version,
            "license": lic,
            "url": homepage,
            "source": f"https://launchpad.net/ubuntu/+source/{src_pkg}",
        }

    def license_files(self, name):
        cp = self._copyright_path(name)
        return [cp] if cp else []

    def spdx_text(self, identifier):
        # Map common SPDX / Debian license identifiers to /usr/share/common-licenses/*
        mapping = {
            "GPL-2": "GPL-2",
            "GPL-2.0": "GPL-2",
            "GPL-2.0-only": "GPL-2",
            "GPL-2.0-or-later": "GPL-2",
            "GPL-2+": "GPL-2",
            "GPL-3": "GPL-3",
            "GPL-3.0": "GPL-3",
            "GPL-3.0-only": "GPL-3",
            "GPL-3.0-or-later": "GPL-3",
            "GPL-3+": "GPL-3",
            "LGPL-2": "LGPL-2",
            "LGPL-2.0": "LGPL-2",
            "LGPL-2.1": "LGPL-2.1",
            "LGPL-2.1-only": "LGPL-2.1",
            "LGPL-2.1-or-later": "LGPL-2.1",
            "LGPL-2.1+": "LGPL-2.1",
            "LGPL-3": "LGPL-3",
            "LGPL-3.0": "LGPL-3",
            "LGPL-3.0-only": "LGPL-3",
            "LGPL-3.0-or-later": "LGPL-3",
            "LGPL-3+": "LGPL-3",
            "Apache-2.0": "Apache-2.0",
            "BSD": "BSD",
        }
        mapped = mapping.get(identifier, identifier)
        candidate = self.common_licenses / mapped
        if candidate.is_file():
            return candidate
        return None


def detect_system(qt_plugins, backend="auto"):
    if backend == "pacman":
        return Pacman(qt_plugins)
    if backend == "dpkg":
        return Dpkg(qt_plugins)
    if shutil.which("pacman") is not None:
        return Pacman(qt_plugins)
    if shutil.which("dpkg-query") is not None:
        return Dpkg(qt_plugins)
    raise ValueError("Bundled library notices need pacman (Arch Linux) or dpkg-query (Debian/Ubuntu)")


def bundled_files(appdir):
    usr = appdir / "usr"
    return sorted(p for pattern in ("lib/*.so*", "plugins/*/*.so")
                  for p in usr.glob(pattern) if p.is_file())


def stage(appdir, destination, system, extra_texts=EXTRA_TEXTS):
    files = bundled_files(appdir)
    hosts = {path: system.host_path(path, appdir) for path in files}
    owners = system.owners(sorted(set(hosts.values())))
    packages = {}
    for path, host in hosts.items():
        if host not in owners:
            raise ValueError(f"No package owns {host} (bundled as {path.relative_to(appdir)})")
        packages.setdefault(owners[host], []).append(path.name)

    third_party = destination / "third-party"
    shutil.rmtree(third_party, ignore_errors=True)
    sections = []
    for name in sorted(packages):
        if is_qt_package(name):
            continue
        info = system.package(name)
        expression = license_expression(name, info["license"])
        texts = []
        base_name = name.split(":", 1)[0]
        extra = extra_texts / base_name
        package_texts = list(system.license_files(name))
        if extra.is_dir():
            package_texts += sorted(p for p in extra.iterdir() if p.is_file())
        referenced_common = set()
        for text in package_texts:
            target = third_party / base_name / text.name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(text, target)
            texts.append(target)
            # Debian copyright files often reference /usr/share/common-licenses/*
            if isinstance(system, Dpkg):
                content = text.read_text(encoding="utf-8", errors="replace")
                referenced_common.update(COMMON_LICENSE_REF.findall(content))
        for ref in sorted(referenced_common):
            common_file = system.spdx_text(ref)
            if common_file:
                target = third_party / "spdx" / common_file.name
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(common_file, target)
                if target not in texts:
                    texts.append(target)
        for identifier in license_ids(expression):
            text = system.spdx_text(identifier)
            if not text and COPYLEFT.match(identifier):
                # On Debian/Ubuntu, package copyright files may inline the full license or reference common-licenses
                if not isinstance(system, Dpkg) or not texts:
                    raise ValueError(f"No license text for {identifier} of bundled package {name} ({expression})")
            if text:
                # 共通のライセンス本文は spdx/ に1つだけ置き、各ライブラリから参照する。
                target = third_party / "spdx" / text.name
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(text, target)
                if target not in texts:
                    texts.append(target)
        if not texts:
            raise ValueError(f"No license text for bundled package {name} ({expression})")
        links = ", ".join(f"[{p.relative_to(destination).as_posix()}]({p.relative_to(destination).as_posix()})"
                          for p in texts)
        lines = [f"## {name} {info['version']}", "",
                 "- Files: " + ", ".join(f"`{file}`" for file in sorted(packages[name])),
                 f"- License: {expression}",
                 f"- License texts: {links}"]
        if info["url"]:
            lines.append(f"- Upstream: [{info['url']}]({info['url']})")
        lines.append(f"- Source: [{info['source']}]({info['source']})")
        sections.append("\n".join(lines))

    distro = getattr(system, "distro_label", "Linux")
    index = (f"# Bundled library licenses\n\n"
             f"Besides Qt, this AppImage bundles the libraries below, taken from {distro} packages.\n"
             "Each library is distributed under its own license; the license texts are in `third-party/`.\n"
             "Corresponding source is available from the distribution package under \"Source\"\n"
             "and from upstream.\n"
             "Qt's notices are listed separately in \"Third-party licenses in Qt\".\n\n"
             + "\n\n".join(sections) + "\n")
    destination.mkdir(parents=True, exist_ok=True)
    (destination / "THIRD-PARTY-NOTICES.md").write_text(index, encoding="utf-8")
    return sorted(name for name in packages if not is_qt_package(name))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--appdir", type=Path, required=True)
    parser.add_argument("--qt-plugins", type=Path, required=True,
                        help="Qt plugin directory the AppDir plugins were copied from")
    parser.add_argument("--destination", type=Path, required=True)
    parser.add_argument("--backend", choices=("auto", "pacman", "dpkg"), default="auto",
                        help="Package manager backend (default: auto-detect pacman or dpkg)")
    args = parser.parse_args()
    try:
        system = detect_system(args.qt_plugins, backend=args.backend)
        packages = stage(args.appdir, args.destination, system)
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Bundled library notices failed: {error}\n")
    print(f"Staged notices of {len(packages)} bundled packages in {args.destination}")


if __name__ == "__main__":
    main()
